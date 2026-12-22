#include "meetings.h"

#include "demos/map_presses.h"
#include "text.h"

#include <algorithm>
#include <cstdlib>
#include <unordered_map>
#include <utility>

// how the both-robots logic is read from the entity lump: see
// docs/re/coop_meetings.md, "How the reader works".
namespace p2sr::meetings {
	namespace {
		using demos::is_class;
		using demos::is_trigger;
		using source_t = demos::input_source_t;

		// a map's outputs by what they send, and its entities by name.
		struct lump_t {
			const demos::map_io_t&                         m_io;
			demos::map_inputs_t                            m_inputs;
			std::unordered_map< std::string, std::size_t > m_named;  // lowercase name: its first entity

			explicit lump_t( const demos::map_io_t& io )
			    : m_io{ io }, m_inputs{ io } {
				for( std::size_t index = 0; index < io.m_entities.size( ); ++index ) {
					if( !io.m_entities[ index ].m_target_name.empty( ) )
						m_named.emplace( lowercase( io.m_entities[ index ].m_target_name ), index );
				}
			}

			const demos::map_io_entity_t* named( const std::string& name ) const {
				const auto found = m_named.find( lowercase( name ) );
				return found == m_named.end( ) ? nullptr : &m_io.m_entities[ found->second ];
			}
		};

		std::vector< source_t > sources( const lump_t& lump, const std::string& name, const char* input ) {
			return demos::input_sources( lump.m_inputs, name, input );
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

			// presses go to read_presses.
			candidate.m_why = "a half comes from " + first_other( is_trigger );
			return candidate;
		}

		// a press group (demos::press_groups): a both-press named by its logic,
		// a nameless listener by its first OnAllTrue target. its window is its
		// shortest press; a listener's buttons that reset themselves leave it
		// out: the map's timers decide.
		candidate_t read_presses( const lump_t& lump, const demos::press_group_t& group ) {
			candidate_t                   candidate;
			meeting_t&                    meeting  = candidate.m_meeting;
			const demos::map_io_entity_t& logic    = lump.m_io.m_entities[ group.m_entity ];
			const bool                    listener = is_class( logic, "logic_branch_listener" );
			const char*                   fired    = listener ? "OnAllTrue" : is_class( logic, "math_counter" ) ? "OnHitMax"
			                                                                                                    : "OnChangeToAllTrue";
			meeting.m_kind                         = kind_t::both_press;
			meeting.m_logic                        = logic.m_target_name.empty( ) ? demos::first_output( lump.m_io, logic, fired )->m_target : logic.m_target_name;
			meeting.m_name                         = short_name( meeting.m_logic );
			meeting.m_window                       = group.m_presses.front( ).m_lasts;
			for( const demos::map_press_t& press : group.m_presses ) {
				meeting.m_presses.push_back( { press.m_entity, press.m_position } );
				meeting.m_window = std::min( meeting.m_window, press.m_lasts );
			}
			if( listener && meeting.m_window > 0.0f )
				meeting.m_window = -1.0f;
			choose_met( lump, logic, fired, meeting, listener );
			candidate.m_known = true;
			return candidate;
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

		const std::vector< demos::press_group_t > groups = demos::press_groups( lump.m_inputs );
		auto                                      group  = groups.begin( );
		for( std::size_t index = 0; index < io.m_entities.size( ); ++index ) {
			const demos::map_io_entity_t& entity = io.m_entities[ index ];
			candidate_t                   candidate;
			if( group != groups.end( ) && group->m_entity == index )
				candidate = read_presses( lump, *group++ );
			else if( is_class( entity, "logic_coop_manager" ) && !entity.m_target_name.empty( ) && demos::first_output( io, entity, "OnChangeToAllTrue" ) )
				candidate = read_coop_manager( lump, entity );
			else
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
