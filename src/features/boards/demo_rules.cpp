#include "demo_rules.h"

#include "player_size.h"
#include "text.h"
#include "ticks.h"

#include <algorithm>
#include <cmath>
#include <limits>

// a demo's split rules on entity inputs and portals: which of them the demo
// shows, and when they fired.
namespace p2sr::boards {
	namespace {
		// how far an input is followed back through relays and proxies.
		constexpr int max_depth{ 12 };

		enum class source_kind_t : std::uint8_t {
			touch,    // the player's box met a trigger's
			leave,    // and left it
			press,    // a button went down (an unnamed one is known by where it is)
			release,  // and came back up
			portal,   // a portal was placed in a portal detector's box
			movie,    // a logic_playmovie got its input: the server had the player play its movie
		};

		// one sender of an input: the entity (an index of the map's), and
		// the ticks from it to the input.
		struct source_t {
			source_kind_t m_kind;
			std::size_t   m_entity;
			std::int32_t  m_delay;
			bool          m_once;  // only its first time sends it

			// a trigger that starts off: what turns it on. it fires from the
			// first of those on, at once when the player is in it then.
			std::vector< source_t > m_enable{ };
		};

		// an output's delay in ticks: the event queue sends it on the
		// first tick at or past its time.
		std::int32_t delay_ticks( float seconds ) noexcept {
			return seconds > 0.0f
			           ? static_cast< std::int32_t >( std::ceil( seconds / default_interval_per_tick - 0.01f ) )
			           : 0;
		}

		// "door*" against "door_1".
		bool prefix_matches( const std::string& pattern, const std::string& name ) noexcept {
			return pattern.back( ) == '*' &&
			       starts_without_case( name.c_str( ), pattern.c_str( ), pattern.size( ) - 1 );
		}

		// an entity name against an output's or a rule's target, either of
		// which may end in '*'; names don't care for case in the engine.
		bool names_match( const std::string& left, const std::string& right ) noexcept {
			if( left.empty( ) || right.empty( ) )
				return false;

			return equal_without_case( left, right.c_str( ) ) || prefix_matches( left, right ) ||
			       prefix_matches( right, left );
		}

		// follows inputs back to what sends them.
		class Senders {
		public:
			Senders( const demos::map_io_t& map, bool coop ) : m_map( map ), m_coop( coop ) {
				m_owners.resize( map.m_outputs.size( ) );

				for( std::size_t index = 0; index < map.m_entities.size( ); ++index ) {
					const demos::map_io_entity_t& entity = map.m_entities[ index ];
					std::fill_n( m_owners.begin( ) + static_cast< std::ptrdiff_t >( entity.m_first_output ),
					             entity.m_output_count, index );
				}
			}

			// every sender of a rule's input; false when any can't be judged.
			bool rule( const triggers::rule_t& rule, std::vector< source_t >& sources ) const {
				sources.clear( );
				const std::string* parameter = rule.m_has_parameter ? &rule.m_parameter : nullptr;

				// an entity by name.
				if( !rule.m_target_name.empty( ) )
					return input( rule.m_target_name, rule.m_input_name, parameter, 0, 0, sources );

				// a class: the inputs sent to each of its entities by name.
				bool any{ };

				for( const demos::map_io_entity_t& entity : m_map.m_entities ) {
					if( !triggers::name_matches( rule.m_class_name, entity.m_class_name.c_str( ) ) )
						continue;

					any = true;

					if( !entity.m_target_name.empty( ) &&
					    !input( entity.m_target_name, rule.m_input_name, parameter, 0, 0, sources ) )
						return false;
				}

				if( !any )
					return false;

				// and those sent to the class itself.
				if( sent( rule.m_class_name, rule.m_input_name.c_str( ) ) &&
				    !input( rule.m_class_name, rule.m_input_name, parameter, 0, 0, sources ) )
					return false;

				return !sources.empty( );
			}

		private:
			// what sends input to the entities called name, delay ticks
			// before it arrives.
			bool input( const std::string& name, const std::string& input_name, const std::string* parameter,
			            std::int32_t delay, int depth, std::vector< source_t >& sources ) const {
				if( name.empty( ) || depth > max_depth )
					return false;

				// a button used or pressed goes down, whoever did it.
				const bool press = equal_without_case( input_name, "Use" ) || equal_without_case( input_name, "Press" );
				if( press && !parameter ) {
					const std::size_t button = named( name );
					if( button < m_map.m_entities.size( ) &&
					    demos::button_class( m_map.m_entities[ button ].m_class_name ) ) {
						sources.push_back( { source_kind_t::press, button, delay, false } );
						return true;
					}
				}

				// a movie played: the server has each player run its line, which
				// the demo keeps (docs/re/coop.md, "The AMC intro").
				const bool play_movie = equal_without_case( input_name, "PlayMovieForAllPlayers" ) ||
				                        equal_without_case( input_name, "PlayMovie" );
				if( play_movie && !parameter ) {
					const std::size_t movie = named( name );
					if( movie < m_map.m_entities.size( ) &&
					    equal_without_case( m_map.m_entities[ movie ].m_class_name, "logic_playmovie" ) ) {
						sources.push_back( { source_kind_t::movie, movie, delay, false } );
						return true;
					}
				}

				// every output in the map that sends it; each has to be one the demo shows.
				bool any{ };

				for( std::size_t index = 0; index < m_map.m_outputs.size( ); ++index ) {
					const demos::map_io_output_t& output = m_map.m_outputs[ index ];
					if( !sends( output, name, input_name.c_str( ) ) )
						continue;

					if( parameter && output.m_parameter != *parameter )
						continue;

					any = true;

					if( !sender( m_owners[ index ], output, delay + delay_ticks( output.m_delay ), depth, sources ) )
						return false;
				}

				if( any )
					return true;

				// nothing in the map does.
				return equal_without_case( input_name, "EnableRefire" ) && refire( name, delay, depth, sources );
			}

			// a relay lets itself fire again, after its last output
			// (docs/re/demo_entity_rules.md).
			bool refire( const std::string& name, std::int32_t delay, int depth,
			             std::vector< source_t >& sources ) const {
				const std::size_t relay = named( name );
				if( relay >= m_map.m_entities.size( ) )
					return false;

				const demos::map_io_entity_t& entity = m_map.m_entities[ relay ];
				if( !equal_without_case( entity.m_class_name, "logic_relay" ) ||
				    ( entity.m_spawnflags & ( sdk::SF_REMOVE_ON_FIRE | sdk::SF_ALLOW_FAST_RETRIGGER ) ) != 0 )
					return false;

				// so it is as late as its longest delay.
				float longest{ };

				for( std::size_t output = 0; output < entity.m_output_count; ++output )
					longest = std::max( longest, m_map.m_outputs[ entity.m_first_output + output ].m_delay );

				return input( name, "Trigger", nullptr, delay + delay_ticks( longest + 0.001f ), depth + 1, sources );
			}

			// the only entity called name; none (the map's count) for no
			// entity or more than one.
			std::size_t named( const std::string& name ) const noexcept {
				std::size_t found = m_map.m_entities.size( );

				for( std::size_t index = 0; index < m_map.m_entities.size( ); ++index ) {
					if( !equal_without_case( m_map.m_entities[ index ].m_target_name, name.c_str( ) ) )
						continue;

					if( found != m_map.m_entities.size( ) )
						return m_map.m_entities.size( );

					found = index;
				}

				return found;
			}

			// the output sends input to the entities called name.
			static bool sends( const demos::map_io_output_t& output, const std::string& name,
			                   const char* input_name ) noexcept {
				return equal_without_case( output.m_input, input_name ) && names_match( output.m_target, name );
			}

			// whether anything in the map does.
			bool sent( const std::string& name, const char* input_name ) const noexcept {
				for( const demos::map_io_output_t& output : m_map.m_outputs ) {
					if( sends( output, name, input_name ) )
						return true;
				}

				return false;
			}

			// a trigger fires output: the player touched it, or left it.
			bool trigger_sender( std::size_t index, const demos::map_io_output_t& output, std::int32_t delay, int depth,
			                     std::vector< source_t >& sources ) const {
				const demos::map_io_entity_t& entity = m_map.m_entities[ index ];
				const std::string&            fired  = output.m_output;

				// one only some entities touch isn't the player's alone; in
				// coop the partner touches it too.
				if( m_coop || !entity.m_filter.empty( ) || ( entity.m_spawnflags & sdk::SF_TRIGGER_ALLOW_CLIENTS ) == 0 )
					return false;

				// one that can be turned off may be off when touched.
				if( !entity.m_target_name.empty( ) && sent( entity.m_target_name, "Disable" ) )
					return false;

				const bool leaves = equal_without_case( fired, "OnEndTouch" ) ||
				                    equal_without_case( fired, "OnEndTouchAll" );
				const bool touches = equal_without_case( fired, "OnStartTouch" ) ||
				                     equal_without_case( fired, "OnStartTouchAll" ) ||
				                     equal_without_case( fired, "OnTrigger" );
				const bool catapults = equal_without_case( fired, "OnCatapulted" ) &&
				                       equal_without_case( entity.m_class_name, "trigger_catapult" );
				if( !leaves && !touches && !catapults )
					return false;

				const bool trigger_once = equal_without_case( entity.m_class_name, "trigger_once" );
				if( leaves && trigger_once )
					return false;

				source_t source{ };
				source.m_kind   = leaves ? source_kind_t::leave : source_kind_t::touch;
				source.m_entity = index;
				source.m_delay  = delay;
				source.m_once   = output.m_times == 1 || trigger_once;

				// one that starts off fires once something turns it on.
				if( entity.m_start_disabled &&
				    ( leaves || !input( entity.m_target_name, "Enable", nullptr, 0, depth + 1, source.m_enable ) ) )
					return false;

				sources.push_back( std::move( source ) );
				return true;
			}

			// the entity at index fires output: what makes it.
			bool sender( std::size_t index, const demos::map_io_output_t& output, std::int32_t delay, int depth,
			             std::vector< source_t >& sources ) const {
				const demos::map_io_entity_t& entity = m_map.m_entities[ index ];
				const std::string&            fired  = output.m_output;
				const bool                    once   = output.m_times == 1;

				// a user output, from its input.
				if( starts_without_case( fired.c_str( ), "OnUser" ) && fired.size( ) == 7 )
					return input( entity.m_target_name, "FireUser" + fired.substr( 6 ), nullptr, delay, depth + 1,
					              sources );

				// a trigger, from the player who meets its box.
				if( starts_without_case( entity.m_class_name.c_str( ), "trigger_" ) && entity.m_box )
					return trigger_sender( index, output, delay, depth, sources );

				// any portal placed in its box: the moon shot's (sp_a4_finale4).
				if( equal_without_case( entity.m_class_name, "func_portal_detector" ) && entity.m_box ) {
					if( !equal_without_case( fired, "OnStartTouchPortal" ) || entity.m_start_disabled )
						return false;

					sources.push_back( { source_kind_t::portal, index, delay, once } );
					return true;
				}

				// a button that goes down or comes back up.
				if( demos::button_class( entity.m_class_name ) ) {
					if( equal_without_case( fired, "OnPressed" ) ) {
						sources.push_back( { source_kind_t::press, index, delay, once } );
						return true;
					}

					if( equal_without_case( fired, "OnUnPressed" ) ) {
						sources.push_back( { source_kind_t::release, index, delay, once } );
						return true;
					}

					return false;
				}

				// a relay or a proxy only passes on what was sent to it.
				if( equal_without_case( entity.m_class_name, "logic_relay" ) &&
				    equal_without_case( fired, "OnTrigger" ) )
					return !entity.m_start_disabled &&
					       input( entity.m_target_name, "Trigger", nullptr, delay, depth + 1, sources );

				if( equal_without_case( entity.m_class_name, "func_instance_io_proxy" ) &&
				    starts_without_case( fired.c_str( ), "OnProxyRelay" ) )
					return input( entity.m_target_name, fired, nullptr, delay, depth + 1, sources );

				// a chamber door says it opens or closes as it is told to.
				if( equal_without_case( entity.m_class_name, "prop_testchamber_door" ) ) {
					if( equal_without_case( fired, "OnOpen" ) )
						return input( entity.m_target_name, "Open", nullptr, delay, depth + 1, sources );

					if( equal_without_case( fired, "OnClose" ) )
						return input( entity.m_target_name, "Close", nullptr, delay, depth + 1, sources );
				}

				return false;
			}

			const demos::map_io_t&     m_map;
			bool                       m_coop;
			std::vector< std::size_t > m_owners;  // each output's entity
		};

		// the player's box meets an entity's at a position.
		bool inside( const demos::map_io_entity_t& entity, const vector_t& feet ) noexcept {
			const bool meets_x = feet.m_x + hull_half > entity.m_mins.m_x && feet.m_x - hull_half < entity.m_maxs.m_x;
			const bool meets_y = feet.m_y + hull_half > entity.m_mins.m_y && feet.m_y - hull_half < entity.m_maxs.m_y;
			const bool meets_z = feet.m_z + player_height > entity.m_mins.m_z && feet.m_z < entity.m_maxs.m_z;

			return meets_x && meets_y && meets_z;
		}

		// a point in an entity's box.
		bool contains( const demos::map_io_entity_t& entity, const vector_t& point ) noexcept {
			const bool inside_x = point.m_x >= entity.m_mins.m_x && point.m_x <= entity.m_maxs.m_x;
			const bool inside_y = point.m_y >= entity.m_mins.m_y && point.m_y <= entity.m_maxs.m_y;
			const bool inside_z = point.m_z >= entity.m_mins.m_z && point.m_z <= entity.m_maxs.m_z;

			return inside_x && inside_y && inside_z;
		}

		// a movie's line names the logic_playmovie last ("playvideo_exitcommand_nointerrupt
		// coop_outro end_movie vault-movie_outro").
		bool plays_movie( const std::string& command, const std::string& name ) noexcept {
			if( !starts_without_case( command.c_str( ), "playvideo_exitcommand" ) || name.empty( ) )
				return false;

			// the line's last word.
			const std::size_t end = command.find_last_not_of( " \n;" ) + 1;

			const std::size_t space = end > 0 ? command.rfind( ' ', end - 1 ) : std::string::npos;
			const std::size_t start = space == std::string::npos ? 0 : space + 1;

			return end - start == name.size( ) &&
			       starts_without_case( command.c_str( ) + start, name.c_str( ), name.size( ) );
		}

		// the tick between two positions where the player's box crosses
		// into (or out of) an entity's: the latest axis to cross, along the
		// line between them.
		std::int32_t crossing( const demos::map_io_entity_t& entity, const demos::demo_position_t& from,
		                       const demos::demo_position_t& to, bool entering ) noexcept {
			// the entity's box, grown by the player's, and the way the player went.
			const float low[ 3 ]{ entity.m_mins.m_x - hull_half, entity.m_mins.m_y - hull_half,
			                      entity.m_mins.m_z - player_height };
			const float high[ 3 ]{ entity.m_maxs.m_x + hull_half, entity.m_maxs.m_y + hull_half, entity.m_maxs.m_z };
			const float start[ 3 ]{ from.m_origin.m_x, from.m_origin.m_y, from.m_origin.m_z };
			const float end[ 3 ]{ to.m_origin.m_x, to.m_origin.m_y, to.m_origin.m_z };

			// how far along that way the last axis goes in, or the first one out.
			float fraction = entering ? 0.0f : 1.0f;

			for( int axis = 0; axis < 3; ++axis ) {
				const float step = end[ axis ] - start[ axis ];
				if( std::fabs( step ) < 1e-4f )
					continue;

				const float near = ( ( step > 0.0f ) == entering ? low[ axis ] : high[ axis ] );
				const float at   = ( near - start[ axis ] ) / step;
				fraction         = entering ? std::max( fraction, at ) : std::min( fraction, at );
			}

			fraction = std::clamp( fraction, 0.0f, 1.0f );
			return from.m_tick + static_cast< std::int32_t >(
			                         std::ceil( fraction * static_cast< float >( to.m_tick - from.m_tick ) - 0.01f ) );
		}

		// a press's or gate's server tick on the positions' clock; -1 for none.
		std::int32_t shown_tick( const demo_shows_t& shows, std::int32_t server ) noexcept {
			return shows.m_server_ticks && !shows.m_server_ticks->empty( )
			           ? demos::demo_tick_at( *shows.m_server_ticks, server )
			           : server;
		}

		// an unnamed button's press, by where the button is.
		bool same_button( const demos::map_io_entity_t& entity, const demos::press_change_t& press ) noexcept {
			if( !entity.m_target_name.empty( ) )
				return equal_without_case( entity.m_target_name, press.m_name );

			if( press.m_name[ 0 ] )
				return false;

			const bool same_x = std::fabs( press.m_position.m_x - entity.m_origin.m_x ) < 1.0f;
			const bool same_y = std::fabs( press.m_position.m_y - entity.m_origin.m_y ) < 1.0f;
			const bool same_z = std::fabs( press.m_position.m_z - entity.m_origin.m_z ) < 1.0f;

			return same_x && same_y && same_z;
		}

		void source_ticks( const demos::map_io_t& map, const source_t& source, const demo_shows_t& shows,
		                   std::vector< std::int32_t >& ticks );

		constexpr std::int32_t always{ ( std::numeric_limits< std::int32_t >::min )( ) };
		constexpr std::int32_t never{ ( std::numeric_limits< std::int32_t >::max )( ) };

		// the tick a trigger is on from: the first of what turns it on.
		std::int32_t turned_on_at( const demos::map_io_t& map, const source_t& source, const demo_shows_t& shows ) {
			if( source.m_enable.empty( ) )
				return always;

			std::int32_t                on = never;
			std::vector< std::int32_t > enabled;

			for( const source_t& enable : source.m_enable ) {
				source_ticks( map, enable, shows, enabled );

				if( !enabled.empty( ) )
					on = std::min( on, enabled.front( ) + enable.m_delay );
			}

			return on;
		}

		// the ticks the player's box met a trigger's on, or left it.
		void touch_ticks( const demos::map_io_entity_t& entity, bool entering, std::int32_t on,
		                  const std::vector< demos::demo_position_t >& positions, std::vector< std::int32_t >& ticks ) {
			if( on == never )
				return;

			bool was{ };
			bool turned_on = on == always;

			for( std::size_t index = 0; index < positions.size( ); ++index ) {
				const bool is = inside( entity, positions[ index ].m_origin );

				if( !turned_on && positions[ index ].m_tick >= on ) {
					// on with the player in it: it fires then.
					turned_on = true;

					if( is && entering )
						ticks.push_back( on );
				}
				else if( turned_on && is != was && is == entering ) {
					// between the last position and this one, but not before it was on.
					const std::int32_t tick = index == 0 ? positions[ 0 ].m_tick
					                                     : std::max( on, crossing( entity, positions[ index - 1 ],
					                                                               positions[ index ], entering ) );
					ticks.push_back( tick );
				}

				was = is;
			}
		}

		// a portal was placed: a gate change says so.
		bool portal_placed( const demos::gate_change_t& gate ) noexcept {
			return gate.m_kind == demos::gate_kind_t::portal && gate.m_prop == demos::gate_prop_t::activated &&
			       gate.m_value == 1;
		}

		// the ticks portals were placed in a detector's box on.
		void portal_ticks( const demos::map_io_entity_t& entity, const demo_shows_t& shows,
		                   std::vector< std::int32_t >& ticks ) {
			if( !shows.m_gates )
				return;

			for( const demos::gate_change_t& gate : *shows.m_gates ) {
				if( portal_placed( gate ) && contains( entity, gate.m_position ) )
					ticks.push_back( shown_tick( shows, gate.m_tick ) );
			}
		}

		// the ticks the player was told to play a movie on.
		void movie_ticks( const demos::map_io_entity_t& entity, const demo_shows_t& shows,
		                  std::vector< std::int32_t >& ticks ) {
			if( !shows.m_commands )
				return;

			for( const demos::console_command_t& command : *shows.m_commands ) {
				if( plays_movie( command.m_text, entity.m_target_name ) )
					ticks.push_back( command.m_tick );
			}
		}

		// the ticks a button went down on, or came back up.
		void button_ticks( const demos::map_io_entity_t& entity, bool down, const demo_shows_t& shows,
		                   std::vector< std::int32_t >& ticks ) {
			if( !shows.m_presses )
				return;

			for( const demos::press_change_t& press : *shows.m_presses ) {
				if( press.m_down != down || !same_button( entity, press ) )
					continue;

				const std::int32_t tick = shown_tick( shows, press.m_tick );
				if( tick >= 0 )
					ticks.push_back( tick );
			}
		}

		// does the rule come after one that can't be judged?
		bool follows_unjudged( const triggers::trigger_set_t& set, const std::vector< judgement_t >& judged,
		                       const triggers::rule_t& rule ) noexcept {
			for( std::size_t before = 0; before < set.m_rules.size( ); ++before ) {
				if( set.m_rules[ before ].m_name == rule.m_after && judged[ before ] == judgement_t::unjudged )
					return true;
			}

			return false;
		}

		// the ticks a source sends its input on.
		void source_ticks( const demos::map_io_t& map, const source_t& source, const demo_shows_t& shows,
		                   std::vector< std::int32_t >& ticks ) {
			ticks.clear( );
			const demos::map_io_entity_t& entity = map.m_entities[ source.m_entity ];

			switch( source.m_kind ) {
			case source_kind_t::touch:
			case source_kind_t::leave:
				touch_ticks( entity, source.m_kind == source_kind_t::touch, turned_on_at( map, source, shows ),
				             *shows.m_positions, ticks );
				break;
			case source_kind_t::portal:
				portal_ticks( entity, shows, ticks );
				break;
			case source_kind_t::movie:
				movie_ticks( entity, shows, ticks );
				break;
			default:
				button_ticks( entity, source.m_kind == source_kind_t::press, shows, ticks );
				break;
			}

			if( source.m_once && ticks.size( ) > 1 )
				ticks.resize( 1 );
		}
	}

	void judge_rules( const demos::map_io_t* map, const triggers::trigger_set_t& set, bool coop,
	                  std::vector< judgement_t >& judged ) {
		judged.assign( set.m_rules.size( ), judgement_t::unjudged );
		const demos::map_io_t   none;
		const Senders           senders{ map ? *map : none, coop };
		std::vector< source_t > sources;

		// what does the demo show of each rule?
		for( std::size_t index = 0; index < set.m_rules.size( ); ++index ) {
			const triggers::rule_t& rule = set.m_rules[ index ];
			if( triggers::replayable_rule( set, rule ) ) {
				// the positions show it; a rule that only ends the run is left to the boards' time.
				const bool ends = rule.m_kind == triggers::rule_kind_t::flags ||
				                  rule.m_kind == triggers::rule_kind_t::end;
				judged[ index ] = ends ? judgement_t::skipped : judgement_t::judged;
			}
			else if( rule.m_kind == triggers::rule_kind_t::portal )
				judged[ index ] = judgement_t::judged;
			else if( rule.m_kind == triggers::rule_kind_t::entity && map && senders.rule( rule, sources ) )
				judged[ index ] = judgement_t::judged;
		}

		// a rule after one that never fires never fires either.
		for( bool changed = true; changed; ) {
			changed = false;

			for( std::size_t index = 0; index < set.m_rules.size( ); ++index ) {
				const triggers::rule_t& rule = set.m_rules[ index ];
				if( judged[ index ] != judgement_t::judged || rule.m_after.empty( ) )
					continue;

				if( follows_unjudged( set, judged, rule ) ) {
					judged[ index ] = judgement_t::unjudged;
					changed         = true;
				}
			}
		}
	}

	bool judged_enough( const triggers::trigger_set_t& set, const std::vector< judgement_t >& judged ) noexcept {
		bool starts{ };

		for( std::size_t index = 0; index < set.m_rules.size( ) && index < judged.size( ); ++index ) {
			const triggers::rule_t&  rule   = set.m_rules[ index ];
			const triggers::action_t action = rule.m_action == triggers::action_t::inherit ? set.m_default_action
			                                                                               : rule.m_action;
			const bool               start  = action == triggers::action_t::start || action == triggers::action_t::force_start;
			const bool               minor  = action == triggers::action_t::split || action == triggers::action_t::stop;

			// one that starts, pauses or resumes the run is missing: every time after it is wrong.
			if( judged[ index ] == judgement_t::unjudged && !minor )
				return false;

			starts = starts || start;
		}

		return starts && judged.size( ) == set.m_rules.size( );
	}

	std::string unjudged_names( const triggers::trigger_set_t& set, const std::vector< judgement_t >& judged ) {
		std::string names;

		for( std::size_t index = 0; index < set.m_rules.size( ) && index < judged.size( ); ++index ) {
			if( judged[ index ] == judgement_t::unjudged )
				names += ( names.empty( ) ? "" : ", " ) + set.m_rules[ index ].m_name;
		}

		return names;
	}

	void rule_events( const demos::map_io_t& map, const triggers::trigger_set_t& set,
	                  const std::vector< judgement_t >& judged, const demo_shows_t& shows,
	                  std::vector< triggers::replay_event_t >& events ) {
		events.clear( );

		if( !shows.m_positions || judged.size( ) != set.m_rules.size( ) )
			return;

		const Senders               senders{ map, shows.m_coop };
		std::vector< source_t >     sources;
		std::vector< std::int32_t > ticks;
		bool                        portals{ };

		// the entity rules: every time one of their senders fired.
		for( std::size_t index = 0; index < set.m_rules.size( ); ++index ) {
			const triggers::rule_t& rule = set.m_rules[ index ];

			if( judged[ index ] != judgement_t::judged )
				continue;

			portals = portals || rule.m_kind == triggers::rule_kind_t::portal;

			if( rule.m_kind != triggers::rule_kind_t::entity || !senders.rule( rule, sources ) )
				continue;

			for( const source_t& source : sources ) {
				source_ticks( map, source, shows, ticks );

				for( const std::int32_t tick : ticks )
					events.push_back( { tick + source.m_delay, &rule, 0, 0, {} } );
			}
		}

		// a portal placed: its gun's player (an edict, 1 or 2) and which one.
		if( portals && shows.m_gates ) {
			for( const demos::gate_change_t& gate : *shows.m_gates ) {
				const std::int32_t tick = portal_placed( gate ) ? shown_tick( shows, gate.m_tick ) : -1;
				if( tick < 0 )
					continue;

				triggers::replay_event_t event{ };
				event.m_tick     = tick;
				event.m_player   = gate.m_owner == 2 ? 1 : 0;
				event.m_portal   = gate.m_portal == 2 ? 1 : 0;
				event.m_position = gate.m_position;
				events.push_back( event );
			}
		}

		// in tick order; those of one tick stay in the rules' order.
		std::stable_sort( events.begin( ), events.end( ),
		                  []( const triggers::replay_event_t& left, const triggers::replay_event_t& right ) {
			                  return left.m_tick < right.m_tick;
		                  } );
	}

	void demo_rule_events( const judged_demo_t& demo, const std::vector< demos::demo_position_t >& positions,
	                       const triggers::trigger_set_t& set, std::vector< judgement_t >& judged,
	                       std::vector< triggers::replay_event_t >& events ) {
		events.clear( );

		// the map's outputs say what the demo's entity data shows of the
		// set's entity rules; a set of zones needs neither.
		const bool      coop = demos::recorded_robot( demo.m_bytes, demo.m_size ) != robot_t::none;
		demos::map_io_t io;
		const bool      read = !triggers::replayable( set ) && demo.m_game_root &&
		                  demos::read_map_io( demos::map_file( demo.m_game_root, demo.m_map ), io );
		judge_rules( read ? &io : nullptr, set, coop, judged );

		if( !read )
			return;

		// read what the demo shows of them.
		std::vector< demos::press_change_t >    presses;
		std::vector< demos::gate_change_t >     gates;
		std::vector< demos::server_tick_t >     ticks;
		std::vector< demos::console_command_t > commands;
		demos::read_presses( demo.m_bytes, demo.m_size, presses );
		demos::read_gate_changes( demo.m_bytes, demo.m_size, demos::seen_by_blue, gates );

		// a coop run's positions are on the server's clock already.
		if( !coop )
			demos::read_server_ticks( demo.m_bytes, demo.m_size, ticks );

		demos::read_console_commands( demo.m_bytes, demo.m_size, commands );

		demo_shows_t shows{ };
		shows.m_positions    = &positions;
		shows.m_presses      = &presses;
		shows.m_gates        = &gates;
		shows.m_server_ticks = &ticks;
		shows.m_coop         = coop;
		shows.m_commands     = &commands;
		rule_events( io, set, judged, shows, events );
	}
}
