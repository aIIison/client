#include "demo_rules.h"

#include "text.h"
#include "ticks.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace p2sr::boards {
	namespace {
		// how far an input is followed back through relays and proxies.
		constexpr int max_depth{ 12 };

		// the standing player's box around their feet: a trigger fires when
		// it meets the trigger's.
		constexpr float hull_half{ 16.0f };
		constexpr float hull_height{ 72.0f };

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

		// an entity name against an output's or a rule's target, either of
		// which may end in '*'; names don't care for case in the engine.
		bool names_match( const std::string& left, const std::string& right ) noexcept {
			if( left.empty( ) || right.empty( ) )
				return false;

			const auto prefix = []( const std::string& pattern, const std::string& name ) {
				return pattern.back( ) == '*' &&
				       starts_without_case( name.c_str( ), pattern.c_str( ), pattern.size( ) - 1 );
			};

			return equal_without_case( left, right.c_str( ) ) || prefix( left, right ) || prefix( right, left );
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

				if( !rule.m_target_name.empty( ) )
					return input( rule.m_target_name, rule.m_input_name, parameter, 0, 0, sources );

				// a class: each of its entities, by name, and the class.
				bool any{ };

				for( const demos::map_io_entity_t& entity : m_map.m_entities ) {
					if( !triggers::name_matches( rule.m_class_name, entity.m_class_name.c_str( ) ) )
						continue;

					any = true;

					if( !entity.m_target_name.empty( ) &&
					    !input( entity.m_target_name, rule.m_input_name, parameter, 0, 0, sources ) )
						return false;
				}

				const bool by_class = std::any_of(
				    m_map.m_outputs.begin( ), m_map.m_outputs.end( ), [ & ]( const demos::map_io_output_t& output ) {
					    return equal_without_case( output.m_input, rule.m_input_name.c_str( ) ) &&
					           names_match( output.m_target, rule.m_class_name );
				    } );

				return any &&
				       ( !by_class || input( rule.m_class_name, rule.m_input_name, parameter, 0, 0, sources ) ) &&
				       !sources.empty( );
			}

		private:
			// what sends input to the entities called name, delay ticks
			// before it arrives.
			bool input( const std::string& name, const std::string& input_name, const std::string* parameter,
			            std::int32_t delay, int depth, std::vector< source_t >& sources ) const {
				if( name.empty( ) || depth > max_depth )
					return false;

				// a button used or pressed goes down, whoever did it.
				if( !parameter &&
				    ( equal_without_case( input_name, "Use" ) || equal_without_case( input_name, "Press" ) ) ) {
					const std::size_t button = named( name );
					if( button < m_map.m_entities.size( ) &&
					    demos::is_button( m_map.m_entities[ button ].m_class_name ) ) {
						sources.push_back( { source_kind_t::press, button, delay, false } );
						return true;
					}
				}

				// a movie played: the server has each player run its line, which
				// the demo keeps (docs/re/coop.md, "The AMC intro").
				if( !parameter && ( equal_without_case( input_name, "PlayMovieForAllPlayers" ) ||
				                    equal_without_case( input_name, "PlayMovie" ) ) ) {
					const std::size_t movie = named( name );
					if( movie < m_map.m_entities.size( ) &&
					    equal_without_case( m_map.m_entities[ movie ].m_class_name, "logic_playmovie" ) ) {
						sources.push_back( { source_kind_t::movie, movie, delay, false } );
						return true;
					}
				}

				bool any{ };

				for( std::size_t index = 0; index < m_map.m_outputs.size( ); ++index ) {
					const demos::map_io_output_t& output = m_map.m_outputs[ index ];
					if( !equal_without_case( output.m_input, input_name.c_str( ) ) ||
					    !names_match( output.m_target, name ) || ( parameter && output.m_parameter != *parameter ) )
						continue;

					any = true;

					if( !sender( m_owners[ index ], output, delay + delay_ticks( output.m_delay ), depth, sources ) )
						return false;
				}

				if( any )
					return true;

				// nothing in the map sends it: a relay's own refire, after
				// its outputs (docs/re/demo_entity_rules.md).
				const std::size_t relay = named( name );
				if( equal_without_case( input_name, "EnableRefire" ) && relay < m_map.m_entities.size( ) ) {
					const demos::map_io_entity_t& entity = m_map.m_entities[ relay ];
					if( !equal_without_case( entity.m_class_name, "logic_relay" ) || ( entity.m_spawnflags & 3 ) != 0 )
						return false;

					float longest{ };

					for( std::size_t output = 0; output < entity.m_output_count; ++output )
						longest = std::max( longest, m_map.m_outputs[ entity.m_first_output + output ].m_delay );

					return this->input( name, "Trigger", nullptr, delay + delay_ticks( longest + 0.001f ), depth + 1,
					                    sources );
				}

				return false;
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

			// whether anything in the map sends input to the entities called name.
			bool sent( const std::string& name, const char* input_name ) const noexcept {
				return std::any_of(
				    m_map.m_outputs.begin( ), m_map.m_outputs.end( ), [ & ]( const demos::map_io_output_t& output ) {
					    return equal_without_case( output.m_input, input_name ) && names_match( output.m_target, name );
				    } );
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

				if( starts_without_case( entity.m_class_name.c_str( ), "trigger_" ) && entity.m_box ) {
					// one only some entities touch isn't the player's alone; in
					// coop the partner touches it too. one that can be turned
					// off may be off when touched.
					if( m_coop || !entity.m_filter.empty( ) || ( entity.m_spawnflags & 1 ) == 0 ||
					    ( !entity.m_target_name.empty( ) && sent( entity.m_target_name, "Disable" ) ) )
						return false;

					const bool trigger_once = equal_without_case( entity.m_class_name, "trigger_once" );
					source_t   source{ source_kind_t::touch, index, delay, once || trigger_once };

					if( equal_without_case( fired, "OnEndTouch" ) || equal_without_case( fired, "OnEndTouchAll" ) )
						source.m_kind = source_kind_t::leave;
					else if( !equal_without_case( fired, "OnStartTouch" ) &&
					         !equal_without_case( fired, "OnStartTouchAll" ) &&
					         !equal_without_case( fired, "OnTrigger" ) &&
					         !( equal_without_case( fired, "OnCatapulted" ) &&
					            equal_without_case( entity.m_class_name, "trigger_catapult" ) ) )
						return false;

					if( source.m_kind == source_kind_t::leave && trigger_once )
						return false;

					// one that starts off fires once something turns it on.
					if( entity.m_start_disabled &&
					    ( source.m_kind == source_kind_t::leave ||
					      !input( entity.m_target_name, "Enable", nullptr, 0, depth + 1, source.m_enable ) ) )
						return false;

					sources.push_back( std::move( source ) );
					return true;
				}

				// any portal placed in its box: the moon shot's (sp_a4_finale4).
				if( equal_without_case( entity.m_class_name, "func_portal_detector" ) && entity.m_box ) {
					if( !equal_without_case( fired, "OnStartTouchPortal" ) || entity.m_start_disabled )
						return false;

					sources.push_back( { source_kind_t::portal, index, delay, once } );
					return true;
				}

				if( demos::is_button( entity.m_class_name ) ) {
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

				if( equal_without_case( entity.m_class_name, "logic_relay" ) &&
				    equal_without_case( fired, "OnTrigger" ) )
					return !entity.m_start_disabled &&
					       input( entity.m_target_name, "Trigger", nullptr, delay, depth + 1, sources );

				if( equal_without_case( entity.m_class_name, "func_instance_io_proxy" ) &&
				    starts_without_case( fired.c_str( ), "OnProxyRelay" ) )
					return input( entity.m_target_name, fired, nullptr, delay, depth + 1, sources );

				// a chamber door says it opens or closes as it is told to.
				if( equal_without_case( entity.m_class_name, "prop_testchamber_door" ) &&
				    ( equal_without_case( fired, "OnOpen" ) || equal_without_case( fired, "OnClose" ) ) )
					return input( entity.m_target_name, equal_without_case( fired, "OnOpen" ) ? "Open" : "Close",
					              nullptr, delay, depth + 1, sources );

				return false;
			}

			const demos::map_io_t&     m_map;
			bool                       m_coop;
			std::vector< std::size_t > m_owners;  // each output's entity
		};

		// the player's box meets an entity's at a position.
		bool inside( const demos::map_io_entity_t& entity, const vector_t& feet ) noexcept {
			return feet.m_x + hull_half > entity.m_mins.m_x && feet.m_x - hull_half < entity.m_maxs.m_x &&
			       feet.m_y + hull_half > entity.m_mins.m_y && feet.m_y - hull_half < entity.m_maxs.m_y &&
			       feet.m_z + hull_height > entity.m_mins.m_z && feet.m_z < entity.m_maxs.m_z;
		}

		// a point in an entity's box.
		bool contains( const demos::map_io_entity_t& entity, const vector_t& point ) noexcept {
			return point.m_x >= entity.m_mins.m_x && point.m_x <= entity.m_maxs.m_x && point.m_y >= entity.m_mins.m_y &&
			       point.m_y <= entity.m_maxs.m_y && point.m_z >= entity.m_mins.m_z && point.m_z <= entity.m_maxs.m_z;
		}

		// a movie's line names the logic_playmovie last ("playvideo_exitcommand_nointerrupt
		// coop_outro end_movie vault-movie_outro").
		bool plays_movie( const std::string& command, const std::string& name ) noexcept {
			if( !starts_without_case( command.c_str( ), "playvideo_exitcommand" ) || name.empty( ) )
				return false;

			std::size_t end = command.size( );
			while( end > 0 && ( command[ end - 1 ] == ' ' || command[ end - 1 ] == '\n' || command[ end - 1 ] == ';' ) )
				--end;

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
			const float low[ 3 ]{ entity.m_mins.m_x - hull_half, entity.m_mins.m_y - hull_half,
			                      entity.m_mins.m_z - hull_height };
			const float high[ 3 ]{ entity.m_maxs.m_x + hull_half, entity.m_maxs.m_y + hull_half, entity.m_maxs.m_z };
			const float start[ 3 ]{ from.m_origin.m_x, from.m_origin.m_y, from.m_origin.m_z };
			const float end[ 3 ]{ to.m_origin.m_x, to.m_origin.m_y, to.m_origin.m_z };
			float       fraction = entering ? 0.0f : 1.0f;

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

			return !press.m_name[ 0 ] && std::fabs( press.m_position.m_x - entity.m_origin.m_x ) < 1.0f &&
			       std::fabs( press.m_position.m_y - entity.m_origin.m_y ) < 1.0f &&
			       std::fabs( press.m_position.m_z - entity.m_origin.m_z ) < 1.0f;
		}

		// the ticks a source sends its input on.
		void source_ticks( const demos::map_io_t& map, const source_t& source, const demo_shows_t& shows,
		                   std::vector< std::int32_t >& ticks ) {
			ticks.clear( );
			const demos::map_io_entity_t& entity = map.m_entities[ source.m_entity ];

			if( source.m_kind == source_kind_t::touch || source.m_kind == source_kind_t::leave ) {
				// a trigger that starts off is on from the first of what
				// turns it on.
				std::int32_t on = std::numeric_limits< std::int32_t >::min( );

				if( !source.m_enable.empty( ) ) {
					on = std::numeric_limits< std::int32_t >::max( );
					std::vector< std::int32_t > enabled;

					for( const source_t& enable : source.m_enable ) {
						source_ticks( map, enable, shows, enabled );

						if( !enabled.empty( ) )
							on = std::min( on, enabled.front( ) + enable.m_delay );
					}
				}

				const std::vector< demos::demo_position_t >& positions = *shows.m_positions;
				const bool                                   entering  = source.m_kind == source_kind_t::touch;
				bool                                         was{ };
				bool turned_on = on == std::numeric_limits< std::int32_t >::min( );

				for( std::size_t index = 0;
				     index < positions.size( ) && on != std::numeric_limits< std::int32_t >::max( ); ++index ) {
					const bool is = inside( entity, positions[ index ].m_origin );

					if( !turned_on && positions[ index ].m_tick >= on ) {
						// on with the player in it: it fires then.
						turned_on = true;

						if( is && entering )
							ticks.push_back( on );
					}
					else if( turned_on && is != was && is == entering ) {
						ticks.push_back( index == 0 ? positions[ 0 ].m_tick
						                            : std::max( on, crossing( entity, positions[ index - 1 ],
						                                                      positions[ index ], entering ) ) );
					}

					was = is;
				}
			}
			else if( source.m_kind == source_kind_t::portal ) {
				for( std::size_t index = 0; shows.m_gates && index < shows.m_gates->size( ); ++index ) {
					const demos::gate_change_t& gate = ( *shows.m_gates )[ index ];
					if( gate.m_kind == demos::gate_kind_t::portal && gate.m_prop == demos::gate_prop_t::activated &&
					    gate.m_value == 1 && contains( entity, gate.m_position ) )
						ticks.push_back( shown_tick( shows, gate.m_tick ) );
				}
			}
			else if( source.m_kind == source_kind_t::movie ) {
				for( std::size_t index = 0; shows.m_commands && index < shows.m_commands->size( ); ++index ) {
					if( plays_movie( ( *shows.m_commands )[ index ].m_text, entity.m_target_name ) )
						ticks.push_back( ( *shows.m_commands )[ index ].m_tick );
				}
			}
			else if( shows.m_presses ) {
				const bool down = source.m_kind == source_kind_t::press;

				for( const demos::press_change_t& press : *shows.m_presses ) {
					const std::int32_t tick =
					    press.m_down == down && same_button( entity, press ) ? shown_tick( shows, press.m_tick ) : -1;
					if( tick >= 0 )
						ticks.push_back( tick );
				}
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

		for( std::size_t index = 0; index < set.m_rules.size( ); ++index ) {
			const triggers::rule_t& rule = set.m_rules[ index ];
			if( triggers::replayable_rule( set, rule ) )
				judged[ index ] = rule.m_kind == triggers::rule_kind_t::flags ||
				                          rule.m_kind == triggers::rule_kind_t::end
				                      ? judgement_t::skipped
				                      : judgement_t::judged;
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

				for( std::size_t before = 0; before < set.m_rules.size( ); ++before ) {
					if( set.m_rules[ before ].m_name == rule.m_after && judged[ before ] == judgement_t::unjudged ) {
						judged[ index ] = judgement_t::unjudged;
						changed         = true;
					}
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
			const bool start = action == triggers::action_t::start || action == triggers::action_t::force_start;

			if( judged[ index ] == judgement_t::unjudged && action != triggers::action_t::split &&
			    action != triggers::action_t::stop )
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
				const std::int32_t tick = gate.m_kind == demos::gate_kind_t::portal &&
				                                  gate.m_prop == demos::gate_prop_t::activated && gate.m_value == 1
				                              ? shown_tick( shows, gate.m_tick )
				                              : -1;
				if( tick >= 0 )
					events.push_back(
					    { tick, nullptr, gate.m_owner == 2 ? 1 : 0, gate.m_portal == 2 ? 1 : 0, gate.m_position } );
			}
		}

		std::stable_sort( events.begin( ), events.end( ),
		                  []( const triggers::replay_event_t& left, const triggers::replay_event_t& right ) {
			                  return left.m_tick < right.m_tick;
		                  } );
	}

	void demo_rule_events( const std::uint8_t* bytes, std::size_t size,
	                       const std::vector< demos::demo_position_t >& positions, const triggers::trigger_set_t& set,
	                       const char* map, const char* game_root, std::vector< judgement_t >& judged,
	                       std::vector< triggers::replay_event_t >& events ) {
		events.clear( );

		// the map's outputs say what the demo's entity data shows of the
		// set's entity rules; a set of zones needs neither.
		const bool      coop = demos::recorded_robot( bytes, size ) != robot_t::none;
		demos::map_io_t io;
		const bool      read = !triggers::replayable( set ) && game_root &&
		                  demos::read_map_io( demos::map_file( game_root, map ), io );
		judge_rules( read ? &io : nullptr, set, coop, judged );

		if( !read )
			return;

		std::vector< demos::press_change_t >    presses;
		std::vector< demos::gate_change_t >     gates;
		std::vector< demos::server_tick_t >     ticks;
		std::vector< demos::console_command_t > commands;
		demos::read_presses( bytes, size, presses );
		demos::read_gate_changes( bytes, size, demos::seen_by_blue, gates );

		if( !coop )
			demos::read_server_ticks( bytes, size, ticks );

		demos::read_console_commands( bytes, size, commands );
		rule_events( io, set, judged, { &positions, &presses, &gates, &ticks, coop, &commands }, events );
	}
}
