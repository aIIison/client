#include "meetings.h"

#include "text.h"

#include <algorithm>
#include <cstdlib>
#include <unordered_map>
#include <utility>

// how the both-robots logic is read from the entity lump: see
// docs/re/coop_meetings.md, "How the reader works".
namespace p2sr::meetings {
	namespace {
		// relays are followed at most this deep back from the logic.
		constexpr int max_depth{ 8 };

		// a source of an input to the logic: the first entity back along the
		// relays that isn't a relay (a trigger, a button), with what it fires
		// and the delay along the way.
		struct source_t {
			std::size_t m_entity{ };
			std::string m_output;
			float       m_delay{ };
			// what the entity at the end sent it (a branch's SetValue 1 or 0); a relay in between doesn't change it.
			std::string m_parameter;
		};

		struct lump_t {
			const demos::map_io_t& m_io;
			// "<target>\n<input>", both lowercase: the outputs that send it.
			std::unordered_map< std::string, std::vector< std::size_t > > m_incoming;
			std::unordered_map< std::string, std::size_t >                m_named;  // lowercase name: its first entity
			std::vector< std::size_t >                                    m_owner;  // each output's entity

			explicit lump_t( const demos::map_io_t& io )
			    : m_io{ io }, m_owner( io.m_outputs.size( ) ) {
				for( std::size_t index = 0; index < io.m_entities.size( ); ++index ) {
					const demos::map_io_entity_t& entity = io.m_entities[ index ];
					if( !entity.m_target_name.empty( ) )
						m_named.emplace( lowercase( entity.m_target_name ), index );
					for( std::size_t output = entity.m_first_output; output < entity.m_first_output + entity.m_output_count; ++output ) {
						m_owner[ output ] = index;
						m_incoming[ key( io.m_outputs[ output ].m_target, io.m_outputs[ output ].m_input ) ].push_back( output );
					}
				}
			}

			static std::string key( const std::string& target, const std::string& input ) {
				return lowercase( target ) + '\n' + lowercase( input );
			}

			const demos::map_io_entity_t* named( const std::string& name ) const {
				const auto found = m_named.find( lowercase( name ) );
				return found == m_named.end( ) ? nullptr : &m_io.m_entities[ found->second ];
			}
		};

		bool is_class( const demos::map_io_entity_t& entity, const char* name ) noexcept {
			return equal_without_case( entity.m_class_name, name );
		}

		bool is_trigger( const demos::map_io_entity_t& entity ) noexcept {
			return entity.m_box && starts_without_case( entity.m_class_name.c_str( ), "trigger_" );
		}

		// something a robot presses: a button, a floor button, a lever (a
		// rotating door in the lever instance).
		bool is_press( const demos::map_io_entity_t& entity ) noexcept {
			for( const char* name : { "prop_button", "prop_under_button", "prop_floor_button", "prop_under_floor_button", "prop_floor_ball_button", "prop_floor_cube_button",
			                          "func_button", "func_door_rotating" } ) {
				if( is_class( entity, name ) )
					return true;
			}
			return false;
		}

		// the inputs that make a relay-like entity fire output.
		std::vector< const char* > inputs_firing( const demos::map_io_entity_t& entity, const std::string& output ) {
			if( is_class( entity, "logic_relay" ) && equal_without_case( output, "OnTrigger" ) )
				return { "Trigger" };
			if( is_class( entity, "func_instance_io_proxy" ) && starts_without_case( output.c_str( ), "OnProxyRelay" ) )
				return { output.c_str( ) };
			if( is_class( entity, "logic_coop_manager" ) && equal_without_case( output, "OnChangeToAnyTrue" ) )
				return { "SetStateATrue", "SetStateBTrue" };
			if( is_class( entity, "logic_coop_manager" ) && ( equal_without_case( output, "OnChangeToAllFalse" ) || equal_without_case( output, "OnChangeToAnyFalse" ) ) )
				return { "SetStateAFalse", "SetStateBFalse" };
			return { };
		}

		void trace( const lump_t& lump, const std::string& name, const std::string& input, const std::string& parameter, float delay, int depth,
		            std::vector< std::size_t >& seen, std::vector< source_t >& out ) {
			const auto found = lump.m_incoming.find( lump_t::key( name, input ) );
			if( found == lump.m_incoming.end( ) )
				return;
			for( const std::size_t output_index : found->second ) {
				if( std::find( seen.begin( ), seen.end( ), output_index ) != seen.end( ) )
					continue;
				seen.push_back( output_index );
				const demos::map_io_output_t& output = lump.m_io.m_outputs[ output_index ];
				const std::size_t             from   = lump.m_owner[ output_index ];
				const demos::map_io_entity_t& entity = lump.m_io.m_entities[ from ];
				const float                   at     = delay + output.m_delay;
				const auto                    inputs = inputs_firing( entity, output.m_output );
				const std::string&            sent   = depth == 0 ? output.m_parameter : parameter;
				if( is_trigger( entity ) || is_press( entity ) || inputs.empty( ) || entity.m_target_name.empty( ) || depth >= max_depth ) {
					out.push_back( { from, output.m_output, at, sent } );
					continue;
				}
				for( const char* relayed : inputs )
					trace( lump, entity.m_target_name, relayed, sent, at, depth + 1, seen, out );
			}
		}

		std::vector< source_t > sources( const lump_t& lump, const std::string& name, const char* input ) {
			std::vector< std::size_t > seen;
			std::vector< source_t >    out;
			trace( lump, name, input, std::string{ }, 0.0f, 0, seen, out );
			return out;
		}

		robot_t robot_of( const std::string& output ) noexcept {
			if( contains_without_case( output.c_str( ), "BluePlayer" ) )
				return robot_t::blue;
			if( contains_without_case( output.c_str( ), "OrangePlayer" ) )
				return robot_t::orange;
			return robot_t::any;
		}

		bool same_box( const box_t& one, const box_t& other ) noexcept {
			return one.m_mins.m_x == other.m_mins.m_x && one.m_mins.m_y == other.m_mins.m_y && one.m_mins.m_z == other.m_mins.m_z && one.m_maxs.m_x == other.m_maxs.m_x &&
			       one.m_maxs.m_y == other.m_maxs.m_y && one.m_maxs.m_z == other.m_maxs.m_z;
		}

		// the triggers' boxes, one per box: a box both robots' sources share is any robot's.
		std::vector< box_t > boxes_of( const lump_t& lump, const std::vector< source_t >& found ) {
			std::vector< box_t > boxes;
			for( const source_t& source : found ) {
				const demos::map_io_entity_t& entity = lump.m_io.m_entities[ source.m_entity ];
				const box_t                   box{ robot_of( source.m_output ), entity.m_mins, entity.m_maxs };
				const auto                    same = std::find_if( boxes.begin( ), boxes.end( ), [ & ]( const box_t& known ) {
                    return same_box( known, box );
                } );
				if( same == boxes.end( ) )
					boxes.push_back( box );
				else if( same->m_robot != box.m_robot )
					same->m_robot = robot_t::any;
			}
			return boxes;
		}

		float key_number( const demos::map_io_entity_t& entity, const char* key ) {
			const std::string* value = demos::map_value( entity, key );
			double             number{ };
			return value && parse_decimal( trim( *value ), number ) ? static_cast< float >( number ) : 0.0f;
		}

		// how long a press lasts: from its source in pressed until the source
		// in released from the same entity; -1 when nothing releases it.
		float press_length( const lump_t& lump, const source_t& press, const std::vector< source_t >& released ) {
			const demos::map_io_entity_t& entity = lump.m_io.m_entities[ press.m_entity ];
			float                         length = -1.0f;
			for( const source_t& release : released ) {
				if( release.m_entity != press.m_entity )
					continue;
				float held{ };
				if( equal_without_case( release.m_output, "OnUnPressed" ) )
					return 0.0f;  // held: the press lasts as long as the robot stands on it
				if( equal_without_case( release.m_output, "OnButtonReset" ) )
					held = key_number( entity, "Delay" );
				else if( is_class( entity, "func_door_rotating" ) ) {
					// a lever swings open at speed degrees a second, stays wait seconds, then closes.
					const float speed = key_number( entity, "speed" );
					held              = ( speed > 0.0f ? key_number( entity, "distance" ) / speed : 0.0f ) + key_number( entity, "wait" );
				} else
					continue;
				const float span = held + release.m_delay - press.m_delay;
				length           = length < 0.0f ? span : std::min( length, span );
			}
			return length;
		}

		vector_t position_of( const demos::map_io_entity_t& entity ) noexcept {
			if( !entity.m_box )
				return entity.m_origin;
			return { ( entity.m_mins.m_x + entity.m_maxs.m_x ) * 0.5f, ( entity.m_mins.m_y + entity.m_maxs.m_y ) * 0.5f, ( entity.m_mins.m_z + entity.m_maxs.m_z ) * 0.5f };
		}

		// a press is named by its entity, or by its class when it has no name.
		void add_press( const lump_t& lump, const source_t& source, std::vector< press_t >& presses ) {
			const demos::map_io_entity_t& entity = lump.m_io.m_entities[ source.m_entity ];
			const press_t                 press{ entity.m_target_name.empty( ) ? entity.m_class_name : entity.m_target_name, position_of( entity ) };
			if( std::none_of( presses.begin( ), presses.end( ), [ & ]( const press_t& known ) {
				    return known.m_entity == press.m_entity && known.m_position.m_x == press.m_position.m_x && known.m_position.m_y == press.m_position.m_y &&
				           known.m_position.m_z == press.m_position.m_z;
			    } ) )
				presses.push_back( press );
		}

		// the output of the logic that tells it was met: the earliest one to
		// an entity of the map, other than the logic itself, that isn't a Kill;
		// with reaction, one to a relay or proxy (how a map's response is
		// started) before the rest.
		void choose_met( const lump_t& lump, const demos::map_io_entity_t& logic, const char* fired, meeting_t& meeting, bool reaction = false ) {
			const demos::map_io_output_t* best{ };
			int                           best_rank{ };
			for( std::size_t index = logic.m_first_output; index < logic.m_first_output + logic.m_output_count; ++index ) {
				const demos::map_io_output_t& output = lump.m_io.m_outputs[ index ];
				if( !equal_without_case( output.m_output, fired ) || output.m_times == 0 )
					continue;
				const demos::map_io_entity_t* target = lump.named( output.m_target );
				const bool                    exists = target && !equal_without_case( output.m_target, logic.m_target_name.c_str( ) );
				int                           rank   = exists ? ( equal_without_case( output.m_input, "Kill" ) ? 1 : 2 ) : 0;
				if( reaction && rank == 2 && ( is_class( *target, "logic_relay" ) || is_class( *target, "func_instance_io_proxy" ) ) )
					rank = 3;
				if( !best || rank > best_rank || ( rank == best_rank && output.m_delay < best->m_delay ) ) {
					best      = &output;
					best_rank = rank;
				}
			}
			if( best ) {
				meeting.m_target = best->m_target;
				meeting.m_input  = best->m_input;
				meeting.m_delay  = best->m_delay;
			}
		}

		// "airlock_1-coopman_airlock_success" is "airlock_1"; a logic outside an instance keeps its name.
		std::string short_name( const std::string& logic ) {
			const std::size_t dash = logic.rfind( '-' );
			return dash == std::string::npos || dash == 0 ? logic : logic.substr( 0, dash );
		}

		std::string describe( const lump_t& lump, const source_t& source ) {
			const demos::map_io_entity_t& entity = lump.m_io.m_entities[ source.m_entity ];
			return entity.m_class_name + ( entity.m_target_name.empty( ) ? std::string{ } : " " + entity.m_target_name ) + " " + source.m_output;
		}

		// a candidate: a logic waiting for both, read as far as the map tells.
		struct candidate_t {
			meeting_t   m_meeting;
			bool        m_known{ };  // m_meeting.m_kind came from the map
			std::string m_why;       // when not known: why
			bool        m_not_meeting{ };
		};

		candidate_t read_coop_manager( const lump_t& lump, const demos::map_io_entity_t& logic ) {
			candidate_t candidate;
			meeting_t&  meeting = candidate.m_meeting;
			meeting.m_logic     = logic.m_target_name;
			choose_met( lump, logic, "OnChangeToAllTrue", meeting );

			const std::vector< source_t > halves[]{ sources( lump, logic.m_target_name, "SetStateATrue" ), sources( lump, logic.m_target_name, "SetStateBTrue" ) };
			if( halves[ 0 ].empty( ) && halves[ 1 ].empty( ) ) {
				candidate.m_not_meeting = true;
				candidate.m_why         = "nothing in the map's outputs sets its states";
				return candidate;
			}
			if( halves[ 0 ].empty( ) || halves[ 1 ].empty( ) ) {
				candidate.m_why = "only one of its states is set in the map";
				return candidate;
			}

			const auto all = [ & ]( bool ( *test )( const demos::map_io_entity_t& ) noexcept ) {
				for( const auto& half : halves ) {
					for( const source_t& source : half ) {
						if( !test( lump.m_io.m_entities[ source.m_entity ] ) )
							return false;
					}
				}
				return true;
			};
			const auto first_other = [ & ]( bool ( *test )( const demos::map_io_entity_t& ) noexcept ) {
				for( const auto& half : halves ) {
					for( const source_t& source : half ) {
						if( !test( lump.m_io.m_entities[ source.m_entity ] ) )
							return describe( lump, source );
					}
				}
				return std::string{ };
			};

			if( all( is_trigger ) ) {
				std::vector< source_t > both = halves[ 0 ];
				both.insert( both.end( ), halves[ 1 ].begin( ), halves[ 1 ].end( ) );
				meeting.m_boxes = boxes_of( lump, both );
				if( ends_with( lowercase( logic.m_target_name ), "coopman_exit_level" ) || ends_with( lowercase( logic.m_target_name ), "coop_man_start_transition" ) ) {
					meeting.m_kind = kind_t::exit;
					meeting.m_name = "exit";
				} else if( contains_without_case( logic.m_target_name.c_str( ), "airlock" ) ) {
					meeting.m_kind = kind_t::airlock;
					meeting.m_name = short_name( logic.m_target_name );
				} else {
					meeting.m_name  = short_name( logic.m_target_name );
					candidate.m_why = "both robots in a box; its name doesn't say what it is";
					return candidate;
				}
				candidate.m_known = true;
				return candidate;
			}

			if( all( is_press ) ) {
				const std::vector< source_t > released[]{ sources( lump, logic.m_target_name, "SetStateAFalse" ), sources( lump, logic.m_target_name, "SetStateBFalse" ) };
				float                         window = -1.0f;
				for( std::size_t half = 0; half < 2; ++half ) {
					for( const source_t& press : halves[ half ] ) {
						add_press( lump, press, meeting.m_presses );
						const float length = press_length( lump, press, released[ half ] );
						if( length < 0.0f ) {
							candidate.m_why = "nothing releases " + describe( lump, press );
							return candidate;
						}
						window = window < 0.0f ? length : std::min( window, length );
					}
				}
				meeting.m_kind    = kind_t::both_press;
				meeting.m_name    = short_name( logic.m_target_name );
				meeting.m_window  = window;
				candidate.m_known = true;
				return candidate;
			}

			const std::string other = first_other( is_trigger );
			candidate.m_why         = "a half comes from " + ( other.empty( ) ? first_other( is_press ) : other );
			return candidate;
		}

		// a logic_branch_listener (nameless in the map, so named by its first
		// OnAllTrue target) whose every logic_branch a press sets to 1 and back
		// to 0: it fires once all the presses are down at once, a both-press.
		// a press that resets itself leaves the window out: the map's timers
		// decide. any other listener (a dropper's, a laser's) isn't one.
		bool read_branch_listener( const lump_t& lump, const demos::map_io_entity_t& listener, candidate_t& candidate ) {
			meeting_t& meeting = candidate.m_meeting;
			meeting.m_logic    = listener.m_target_name;
			for( std::size_t index = listener.m_first_output; meeting.m_logic.empty( ) && index < listener.m_first_output + listener.m_output_count; ++index ) {
				if( equal_without_case( lump.m_io.m_outputs[ index ].m_output, "OnAllTrue" ) )
					meeting.m_logic = lump.m_io.m_outputs[ index ].m_target;
			}
			meeting.m_name   = short_name( meeting.m_logic );
			meeting.m_kind   = kind_t::both_press;
			meeting.m_window = -1.0f;
			choose_met( lump, listener, "OnAllTrue", meeting, true );

			for( const auto& [ key, branch ] : listener.m_values ) {
				if( !starts_without_case( key.c_str( ), "Branch" ) )
					continue;
				const std::vector< source_t > set = sources( lump, branch, "SetValue" );
				if( set.empty( ) )
					return false;
				for( const source_t& source : set ) {
					if( !is_press( lump.m_io.m_entities[ source.m_entity ] ) )
						return false;
					if( source.m_parameter == "1" )
						add_press( lump, source, meeting.m_presses );
					else if( equal_without_case( source.m_output, "OnUnPressed" ) )
						meeting.m_window = 0.0f;  // held: both down at once
				}
			}
			candidate.m_known = meeting.m_presses.size( ) >= 2;
			return candidate.m_known;
		}

		// a counter that two presses each add to and take back from after a
		// delay: both within that delay reach its max (Fling Crushers' first door).
		bool read_counter( const lump_t& lump, const demos::map_io_entity_t& counter, candidate_t& candidate ) {
			if( key_number( counter, "max" ) < 2.0f )
				return false;
			const std::vector< source_t > added  = sources( lump, counter.m_target_name, "Add" );
			const std::vector< source_t > undone = sources( lump, counter.m_target_name, "Subtract" );
			meeting_t                     meeting;
			float                         window = -1.0f;
			for( const source_t& add : added ) {
				if( !is_press( lump.m_io.m_entities[ add.m_entity ] ) )
					return false;
				const auto back = std::find_if( undone.begin( ), undone.end( ), [ & ]( const source_t& subtract ) {
					return subtract.m_entity == add.m_entity && subtract.m_output == add.m_output && subtract.m_delay > add.m_delay;
				} );
				if( back == undone.end( ) )
					return false;
				add_press( lump, add, meeting.m_presses );
				window = window < 0.0f ? back->m_delay - add.m_delay : std::min( window, back->m_delay - add.m_delay );
			}
			if( meeting.m_presses.size( ) < 2 )
				return false;

			meeting.m_kind   = kind_t::both_press;
			meeting.m_name   = counter.m_target_name;
			meeting.m_logic  = counter.m_target_name;
			meeting.m_window = window;
			choose_met( lump, counter, "OnHitMax", meeting );
			candidate.m_meeting = std::move( meeting );
			candidate.m_known   = true;
			return true;
		}

		bool fires( const lump_t& lump, const demos::map_io_entity_t& entity, const char* output ) {
			for( std::size_t index = entity.m_first_output; index < entity.m_first_output + entity.m_output_count; ++index ) {
				if( equal_without_case( lump.m_io.m_outputs[ index ].m_output, output ) )
					return true;
			}
			return false;
		}

		// the level's start: the room with the board the robots land in (the
		// spawn area's trigger), else around the enabled first spawns.
		meeting_t read_start( const lump_t& lump ) {
			meeting_t start;
			start.m_kind = kind_t::start;
			start.m_name = "start";
			for( const demos::map_io_entity_t& entity : lump.m_io.m_entities ) {
				if( !is_class( entity, "logic_coop_manager" ) || !ends_with( lowercase( entity.m_target_name ), "coop_man_spawn_area" ) )
					continue;
				std::vector< source_t > found = sources( lump, entity.m_target_name, "SetStateATrue" );
				const auto              other = sources( lump, entity.m_target_name, "SetStateBTrue" );
				found.insert( found.end( ), other.begin( ), other.end( ) );
				found.erase( std::remove_if( found.begin( ), found.end( ),
				                             [ & ]( const source_t& source ) {
					                             return !is_trigger( lump.m_io.m_entities[ source.m_entity ] );
				                             } ),
				             found.end( ) );
				if( found.empty( ) )
					continue;
				start.m_logic = entity.m_target_name;
				start.m_boxes = boxes_of( lump, found );
				for( box_t& box : start.m_boxes )
					box.m_robot = robot_t::any;
				return start;
			}

			// a player's hull is 32 units wide and 72 tall.
			box_t box{ robot_t::any, { }, {} };
			bool  any{ };
			for( const demos::map_io_entity_t& entity : lump.m_io.m_entities ) {
				const std::string* enabled = demos::map_value( entity, "Enabled" );
				if( !is_class( entity, "info_coop_spawn" ) || !enabled || std::atoi( enabled->c_str( ) ) == 0 )
					continue;
				const vector_t mins{ entity.m_origin.m_x - 16.0f, entity.m_origin.m_y - 16.0f, entity.m_origin.m_z };
				const vector_t maxs{ entity.m_origin.m_x + 16.0f, entity.m_origin.m_y + 16.0f, entity.m_origin.m_z + 72.0f };
				box.m_mins = any ? vector_t{ std::min( box.m_mins.m_x, mins.m_x ), std::min( box.m_mins.m_y, mins.m_y ), std::min( box.m_mins.m_z, mins.m_z ) } : mins;
				box.m_maxs = any ? vector_t{ std::max( box.m_maxs.m_x, maxs.m_x ), std::max( box.m_maxs.m_y, maxs.m_y ), std::max( box.m_maxs.m_z, maxs.m_z ) } : maxs;
				any        = true;
			}
			if( any )
				start.m_boxes.push_back( box );
			return start;
		}

		const meeting_t* hand_meeting( const meetings_t* hand, const std::string& logic ) {
			if( !hand )
				return nullptr;
			for( const meeting_t& meeting : hand->m_meetings ) {
				if( meeting.m_hand && !meeting.m_logic.empty( ) && equal_without_case( meeting.m_logic, logic.c_str( ) ) )
					return &meeting;
			}
			return nullptr;
		}

		const other_t* hand_verdict( const meetings_t* hand, const std::string& logic ) {
			if( !hand )
				return nullptr;
			for( const other_t& other : hand->m_not_meetings ) {
				if( other.m_hand && equal_without_case( other.m_logic, logic.c_str( ) ) )
					return &other;
			}
			return nullptr;
		}

		bool ends_level( kind_t kind ) noexcept {
			return kind == kind_t::exit || kind == kind_t::sequence_end;
		}
	}

	void derive_meetings( const demos::map_io_t& io, const std::string& map, const meetings_t* hand, meetings_t& out ) {
		out       = { };
		out.m_map = map;
		const lump_t lump{ io };

		std::vector< std::string > used;  // the logic the hand file names and the map has
		const auto                 take = [ & ]( candidate_t& candidate ) {
            const std::string logic = candidate.m_meeting.m_logic;
            if( const other_t* verdict = hand_verdict( hand, logic ) ) {
                out.m_not_meetings.push_back( *verdict );
                used.push_back( logic );
                return;
            }
            if( const meeting_t* chosen = hand_meeting( hand, logic ) ) {
                meeting_t meeting = std::move( candidate.m_meeting );
                meeting.m_name    = chosen->m_name;
                meeting.m_kind    = chosen->m_kind;
                meeting.m_note    = chosen->m_note;
                meeting.m_hand    = true;
                if( meeting.m_boxes.empty( ) )
                    meeting.m_boxes = chosen->m_boxes;
                out.m_meetings.push_back( std::move( meeting ) );
                used.push_back( logic );
                return;
            }
            if( candidate.m_not_meeting )
                out.m_not_meetings.push_back( { logic, candidate.m_why, false } );
            else if( candidate.m_known )
                out.m_meetings.push_back( std::move( candidate.m_meeting ) );
            else
                out.m_unclassified.push_back( { logic, candidate.m_why, false } );
		};

		meeting_t start = read_start( lump );
		if( !start.m_boxes.empty( ) )
			out.m_meetings.push_back( std::move( start ) );

		for( const demos::map_io_entity_t& entity : io.m_entities ) {
			candidate_t candidate;
			// the map leaves a branch listener nameless
			if( entity.m_target_name.empty( ) && !is_class( entity, "logic_branch_listener" ) )
				continue;
			if( is_class( entity, "logic_coop_manager" ) && fires( lump, entity, "OnChangeToAllTrue" ) )
				candidate = read_coop_manager( lump, entity );
			else if( is_class( entity, "logic_branch_listener" ) && fires( lump, entity, "OnAllTrue" ) ) {
				if( !read_branch_listener( lump, entity, candidate ) )
					continue;
			} else if( !is_class( entity, "math_counter" ) || !fires( lump, entity, "OnHitMax" ) || !read_counter( lump, entity, candidate ) )
				continue;
			take( candidate );
		}

		// hand entries the map doesn't give (no logic, or a logic it doesn't have) stay as they are.
		if( hand ) {
			for( const meeting_t& meeting : hand->m_meetings ) {
				if( meeting.m_hand && std::none_of( used.begin( ), used.end( ), [ & ]( const std::string& logic ) {
					    return equal_without_case( logic, meeting.m_logic.c_str( ) );
				    } ) )
					out.m_meetings.push_back( meeting );
			}
			for( const other_t& other : hand->m_not_meetings ) {
				if( other.m_hand && std::none_of( used.begin( ), used.end( ), [ & ]( const std::string& logic ) {
					    return equal_without_case( logic, other.m_logic.c_str( ) );
				    } ) )
					out.m_not_meetings.push_back( other );
			}
		}

		// a name is a meeting's key: a second one of the same name is called by its logic.
		for( std::size_t index = 0; index < out.m_meetings.size( ); ++index ) {
			meeting_t& meeting = out.m_meetings[ index ];
			for( std::size_t other = 0; other < index; ++other ) {
				if( out.m_meetings[ other ].m_name == meeting.m_name && !meeting.m_logic.empty( ) ) {
					meeting.m_name = meeting.m_logic;
					break;
				}
			}
		}

		// the start first, the level's end last, the rest in the map's order.
		std::stable_partition( out.m_meetings.begin( ), out.m_meetings.end( ), []( const meeting_t& meeting ) {
			return !ends_level( meeting.m_kind );
		} );
	}
}
