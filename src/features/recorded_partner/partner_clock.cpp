#include "replay.h"

#include "console.h"
#include "display_format.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

// the partner's clock (#1425, partner_clock.h): the track's meeting points
// and dependencies, worked out once a demo, and Replay's anchor, waits,
// meetings, catch up and savestates.
namespace p2sr::recorded_partner {
	namespace {
		// faster than the game lets a player move (sv_maxvelocity on each
		// axis): a portal, not a speed.
		constexpr float fastest{ 6100.0f };
		constexpr float ticks_per_second{ 60.0f };
		// a standing player's half width and height around its feet.
		constexpr float hull_half{ 16.0f };
		constexpr float hull_height{ 72.0f };
		// how far an input is followed back to its buttons.
		constexpr int max_depth{ 8 };
		// an unnamed button of the map is the runner's press this near.
		constexpr float button_reach{ 32.0f };

		std::int32_t delay_ticks( float seconds ) noexcept {
			return seconds > 0.0f ? static_cast< std::int32_t >( std::ceil( seconds * ticks_per_second - 0.01f ) ) : 0;
		}

		// owner's portal up at tick nearest to at, within gate_reach; null
		// for none.
		const demos::gate_t* portal_near( const std::vector< demos::gate_t >& gates, std::int32_t owner, std::int32_t tick, const vector_t& at ) noexcept {
			const demos::gate_t* nearest = nullptr;
			float                best    = gate_reach;
			for( const demos::gate_t& gate : gates ) {
				if( gate.m_kind != demos::gate_kind_t::portal || gate.m_owner != owner || gate.m_open > tick || ( gate.m_close >= 0 && gate.m_close <= tick ) )
					continue;
				const float away = apart( gate.m_position, at );
				if( away <= best ) {
					best    = away;
					nearest = &gate;
				}
			}
			return nearest;
		}

		// the robot's moment at or before tick, null before the first or in
		// a gap of the track.
		const demos::track_moment_t* moment_at( const std::vector< demos::track_moment_t >& moments, std::int32_t tick ) noexcept {
			auto at = std::upper_bound( moments.begin( ), moments.end( ), tick, []( std::int32_t wanted, const demos::track_moment_t& one ) {
				return wanted < one.m_tick;
			} );
			if( at == moments.begin( ) )
				return nullptr;
			--at;
			return tick - at->m_tick <= max_moment_gap ? &*at : nullptr;
		}

		// the meeting's box for a robot: its own, else one for either.
		bool box_for( const meetings::meeting_t& meeting, meetings::robot_t robot, meetings::box_t& box ) noexcept {
			const meetings::box_t* any = nullptr;
			for( const meetings::box_t& one : meeting.m_boxes ) {
				if( one.m_robot == robot ) {
					box = one;
					return true;
				}
				if( one.m_robot == meetings::robot_t::any && !any )
					any = &one;
			}
			if( any )
				box = *any;
			return any != nullptr;
		}

		const demos::map_io_entity_t* named( const demos::map_io_t& io, const char* name ) noexcept {
			for( const demos::map_io_entity_t& entity : io.m_entities ) {
				if( equal_without_case( entity.m_target_name, name ) )
					return &entity;
			}
			return nullptr;
		}

		// an output's target names the entity (a target may end in '*').
		bool targets( const std::string& target, const std::string& name ) noexcept {
			if( target.empty( ) || name.empty( ) )
				return false;
			if( target.back( ) == '*' )
				return starts_without_case( name.c_str( ), target.c_str( ), target.size( ) - 1 );
			return equal_without_case( target, name.c_str( ) );
		}

		// the buttons behind the entity at index: its own, when it is one, or
		// those behind every output that reaches it.
		void buttons_behind( const demos::map_io_t& io, std::size_t index, int depth, std::vector< std::size_t >& seen, std::vector< std::size_t >& buttons ) {
			if( depth > max_depth || std::find( seen.begin( ), seen.end( ), index ) != seen.end( ) )
				return;
			seen.push_back( index );
			const demos::map_io_entity_t& entity = io.m_entities[ index ];
			if( demos::is_button( entity.m_class_name ) ) {
				buttons.push_back( index );
				return;
			}
			for( std::size_t owner = 0; owner < io.m_entities.size( ); ++owner ) {
				const demos::map_io_entity_t& sender = io.m_entities[ owner ];
				for( std::size_t at = 0; at < sender.m_output_count; ++at ) {
					if( targets( io.m_outputs[ sender.m_first_output + at ].m_target, entity.m_target_name ) ) {
						buttons_behind( io, owner, depth + 1, seen, buttons );
						break;
					}
				}
			}
		}

		// a press of the runner's is the map's button: by name, or by place
		// for an unnamed one.
		bool pressed( const demos::map_io_entity_t& button, const std::vector< demos::press_change_t >& presses, std::int32_t before ) noexcept {
			return std::any_of( presses.begin( ), presses.end( ), [ & ]( const demos::press_change_t& press ) {
				if( !press.m_down || press.m_tick >= before )
					return false;
				return button.m_target_name.empty( ) || !press.m_name[ 0 ] ? apart( button.m_origin, press.m_position ) <= button_reach
				                                                           : equal_without_case( button.m_target_name, press.m_name );
			} );
		}

		void add( std::vector< dependency_t >& out, dependency_kind_t kind, std::int32_t tick, const demos::gate_t& gate, const char* target = "", const char* input = "",
		          float window = 0.0f ) {
			if( tick < 0 )
				return;
			dependency_t one{ };
			one.m_kind   = kind;
			one.m_tick   = tick;
			one.m_gate   = gate;
			one.m_window = window;
			copy_text( one.m_target, sizeof( one.m_target ), target );
			copy_text( one.m_input, sizeof( one.m_input ), input );
			out.push_back( one );
		}

		// what a dependency waits for, for the console.
		const char* dependency_name( dependency_kind_t kind ) noexcept {
			switch( kind ) {
			case dependency_kind_t::portal:
				return "the runner's portal";
			case dependency_kind_t::door:
				return "a door the runner opens";
			case dependency_kind_t::press:
				return "the runner's half of a press";
			case dependency_kind_t::object:
				return "an object the runner brings";
			}
			return "";
		}
	}

	meetings::robot_t meetings_robot( robot_t robot ) noexcept {
		return robot == robot_t::blue ? meetings::robot_t::blue : robot == robot_t::orange ? meetings::robot_t::orange
		                                                                                   : meetings::robot_t::any;
	}

	bool in_box( const meetings::box_t& box, const vector_t& feet ) noexcept {
		return feet.m_x + hull_half >= box.m_mins.m_x && feet.m_x - hull_half <= box.m_maxs.m_x && feet.m_y + hull_half >= box.m_mins.m_y &&
		       feet.m_y - hull_half <= box.m_maxs.m_y && feet.m_z + hull_height >= box.m_mins.m_z && feet.m_z <= box.m_maxs.m_z;
	}

	vector_t inside( const meetings::box_t& box, const vector_t& from ) noexcept {
		const auto clamp = []( float value, float low, float high ) {
			return low > high ? ( low + high ) * 0.5f : std::clamp( value, low, high );
		};
		return { clamp( from.m_x, box.m_mins.m_x, box.m_maxs.m_x ), clamp( from.m_y, box.m_mins.m_y, box.m_maxs.m_y ), clamp( from.m_z, box.m_mins.m_z, box.m_maxs.m_z ) };
	}

	void track_meetings( const meetings::meetings_t& meetings, robot_t partner, const std::vector< demos::demo_moment_t >& moments,
	                     const std::vector< demos::track_moment_t >& other, std::int32_t run_start, std::int32_t last_command, std::vector< track_meeting_t >& out ) {
		out.clear( );
		const robot_t runner = partner == robot_t::blue ? robot_t::orange : robot_t::blue;
		for( const meetings::meeting_t& meeting : meetings.m_meetings ) {
			track_meeting_t one{ };
			if( meeting.m_kind == meetings::kind_t::start || meeting.m_kind == meetings::kind_t::both_press || meeting.m_target.empty( ) ||
			    !box_for( meeting, meetings_robot( partner ), one.m_box ) || !box_for( meeting, meetings_robot( runner ), one.m_runner_box ) )
				continue;
			copy_text( one.m_name, sizeof( one.m_name ), meeting.m_name.c_str( ) );
			copy_text( one.m_target, sizeof( one.m_target ), meeting.m_target.c_str( ) );
			copy_text( one.m_input, sizeof( one.m_input ), meeting.m_input.c_str( ) );
			one.m_kind   = meeting.m_kind;
			one.m_arrive = one.m_meet = one.m_runner_meet = one.m_runner_arrive = -1;

			// the first tick in the box with the runner in theirs; else the
			// first in the box.
			std::size_t first = moments.size( ), both = moments.size( ), came = other.size( );
			for( std::size_t index = 0; index < moments.size( ); ++index ) {
				const demos::demo_moment_t& moment = moments[ index ];
				if( moment.m_tick <= run_start || !in_box( one.m_box, moment.m_position ) )
					continue;
				if( first == moments.size( ) )
					first = index;
				const demos::track_moment_t* theirs = moment_at( other, moment.m_tick );
				if( theirs && in_box( one.m_runner_box, theirs->m_position ) ) {
					both = index;
					came = static_cast< std::size_t >( theirs - other.data( ) );
					break;
				}
			}
			if( both < moments.size( ) ) {
				std::size_t from = both;
				while( from > 0 && in_box( one.m_box, moments[ from - 1 ].m_position ) && moments[ from - 1 ].m_tick > run_start )
					--from;
				one.m_arrive = moments[ from ].m_tick;
				one.m_meet   = moments[ both ].m_tick + delay_ticks( meeting.m_delay );
				while( came > 0 && in_box( one.m_runner_box, other[ came - 1 ].m_position ) && other[ came - 1 ].m_tick > run_start )
					--came;
				one.m_runner_arrive = other[ came ].m_tick;
				one.m_runner_meet   = one.m_runner_arrive + delay_ticks( meeting.m_delay );
			} else if( first < moments.size( ) ) {
				one.m_arrive = one.m_meet = moments[ first ].m_tick;
			} else if( meeting.m_kind == meetings::kind_t::exit && !moments.empty( ) ) {
				// a challenge mode track ends at the flags: it stands in the box
				// from its last command, nearest to its last place.
				path_t last{ };
				if( !path_at( moments, last_command, last ) )
					continue;
				one.m_arrive = one.m_meet = last_command;
				one.m_placed              = true;
				one.m_place               = inside( one.m_box, last.m_position );
			} else {
				continue;
			}
			out.push_back( one );
		}
		std::sort( out.begin( ), out.end( ), []( const track_meeting_t& left, const track_meeting_t& right ) {
			return left.m_arrive < right.m_arrive;
		} );
	}

	bool runner_opened( const demos::map_io_t& io, const demos::gate_t& gate, const std::vector< demos::press_change_t >& runner_presses, char* target,
	                    std::size_t target_size, char* input, std::size_t input_size ) {
		for( std::size_t owner = 0; owner < io.m_entities.size( ); ++owner ) {
			const demos::map_io_entity_t& sender = io.m_entities[ owner ];
			for( std::size_t at = 0; at < sender.m_output_count; ++at ) {
				const demos::map_io_output_t& output  = io.m_outputs[ sender.m_first_output + at ];
				const demos::map_io_entity_t* reached = named( io, output.m_target.c_str( ) );
				if( !opens( gate.m_name, gate.m_kind, output.m_target.c_str( ), reached ? reached->m_class_name.c_str( ) : "", output.m_input.c_str( ),
				            output.m_parameter.c_str( ) ) )
					continue;
				std::vector< std::size_t > seen, buttons;
				buttons_behind( io, owner, 0, seen, buttons );
				const bool runners = std::any_of( buttons.begin( ), buttons.end( ), [ & ]( std::size_t button ) {
					return pressed( io.m_entities[ button ], runner_presses, gate.m_open );
				} );
				if( !runners )
					continue;
				copy_text( target, target_size, output.m_target.c_str( ) );
				copy_text( input, input_size, output.m_input.c_str( ) );
				return true;
			}
		}
		return false;
	}

	void build_track( replay_demo_t& demo, const meetings::meetings_t* meetings, const demos::map_io_t* io, const demos::robot_track_t* runner ) {
		const std::vector< demos::demo_moment_t >&        moments = demo.m_moments;
		const std::vector< demos::gate_t >&               gates   = demo.m_gates;
		const std::int32_t                                last    = demo.m_commands.empty( ) ? demo.m_run_start : demo.m_commands.back( ).m_tick;
		static const std::vector< demos::track_moment_t > no_moments;
		static const std::vector< demos::press_change_t > no_presses;
		const std::vector< demos::track_moment_t >&       theirs  = runner ? runner->m_moments : no_moments;
		const std::vector< demos::press_change_t >&       presses = runner ? runner->m_presses : no_presses;

		demo.m_meetings.clear( );
		if( meetings )
			track_meetings( *meetings, demo.m_robot, moments, theirs, demo.m_run_start, last, demo.m_meetings );

		std::vector< dependency_t >& out = demo.m_dependencies;
		out.clear( );
		const std::int32_t own   = portal_owner( demo.m_robot );
		const std::int32_t other = own == 1 ? 2 : own == 2 ? 1
		                                                   : 0;

		// D1: the runner's portals its path went through: a step too fast to
		// be walked, from by one of them to by the other (#965), waited for
		// at the approach to the entry.
		for( std::size_t index = 1; other != 0 && index < moments.size( ); ++index ) {
			const demos::demo_moment_t& from = moments[ index - 1 ];
			const demos::demo_moment_t& to   = moments[ index ];
			if( to.m_tick <= from.m_tick || from.m_tick <= demo.m_run_start ||
			    apart( from.m_position, to.m_position ) * ticks_per_second < fastest * static_cast< float >( to.m_tick - from.m_tick ) )
				continue;
			const demos::gate_t* entry = portal_near( gates, other, from.m_tick, from.m_position );
			const demos::gate_t* exit  = portal_near( gates, other, from.m_tick, to.m_position );
			if( !entry || !exit || entry == exit )
				continue;
			demos::gate_t both      = *entry;
			both.m_open             = std::max( entry->m_open, exit->m_open );
			const std::int32_t tick = std::min( hold_tick( both, moments ), from.m_tick );
			add( out, dependency_kind_t::portal, tick, *entry );
			add( out, dependency_kind_t::portal, tick, *exit );
		}

		// D2: a door, fizzler or mover on its path that the runner's press
		// opened, by the map's outputs.
		for( const demos::gate_t& gate : gates ) {
			if( !io || !runner || gate.m_kind == demos::gate_kind_t::portal || gate.m_kind == demos::gate_kind_t::pickup || gate.m_open <= demo.m_run_start )
				continue;
			const std::int32_t tick = hold_tick( gate, moments );
			char               target[ 96 ], input[ 48 ];
			if( tick >= 0 && runner_opened( *io, gate, presses, target, sizeof( target ), input, sizeof( input ) ) )
				add( out, dependency_kind_t::door, tick, gate, target, input );
		}

		// D3: twin levers the runner pressed first (#1032), and its own half
		// of the map's both-robots presses (RP1): before its press.
		std::vector< press_pair_t > pairs;
		press_pairs( demo, pairs );
		for( const press_pair_t& pair : pairs ) {
			if( pair.m_theirs && pair.m_other.m_open <= pair.m_use )
				add( out, dependency_kind_t::press, standing_tick( moments, pair.m_use - press_wait_lead, pair.m_use - 1 ), pair.m_other );
		}
		for( std::size_t index = 0; meetings && index < meetings->m_meetings.size( ); ++index ) {
			const meetings::meeting_t& meeting = meetings->m_meetings[ index ];
			if( meeting.m_kind != meetings::kind_t::both_press || meeting.m_logic.empty( ) )
				continue;
			for( const partner_outcome_t& outcome : demo.m_outcomes ) {
				const bool ours = ( outcome.m_kind == outcome_kind_t::use || outcome.m_kind == outcome_kind_t::press ) &&
				                  std::any_of( meeting.m_presses.begin( ), meeting.m_presses.end( ), [ & ]( const meetings::press_t& press ) {
					                  return equal_without_case( press.m_entity, outcome.m_name );
				                  } );
				if( !ours )
					continue;
				demos::gate_t logic{ };
				copy_text( logic.m_name, sizeof( logic.m_name ), meeting.m_logic.c_str( ) );
				logic.m_kind  = demos::gate_kind_t::mover;
				logic.m_close = -1;
				add( out, dependency_kind_t::press, standing_tick( moments, outcome.m_tick - press_wait_lead, outcome.m_tick - 1 ), logic, meeting.m_logic.c_str( ), "",
				     meeting.m_window );
				break;
			}
		}

		// D4: an object the runner carried last before the partner takes it.
		for( const partner_held_t& held : demo.m_held ) {
			if( held.m_from <= demo.m_run_start || held.m_path.empty( ) )
				continue;
			std::int32_t brought = -1;
			for( const demos::taken_t& taken : demo.m_taken ) {
				if( taken.m_entity == held.m_entity && taken.m_tick < held.m_from )
					brought = taken.m_tick;
			}
			const bool ours_since = std::any_of( demo.m_held.begin( ), demo.m_held.end( ), [ & ]( const partner_held_t& one ) {
				return one.m_entity == held.m_entity && one.m_from > brought && one.m_from < held.m_from;
			} );
			if( brought < 0 || ours_since )
				continue;
			demos::gate_t object{ };
			copy_text( object.m_name, sizeof( object.m_name ), held.m_name[ 0 ] ? held.m_name : "the object" );
			object.m_kind     = demos::gate_kind_t::pickup;
			object.m_open     = brought;
			object.m_close    = -1;
			object.m_position = held.m_path.front( ).m_position;
			add( out, dependency_kind_t::object, standing_tick( moments, std::max( brought, held.m_from - object_wait_lead ), held.m_from - catch_lead ), object );
		}

		std::stable_sort( out.begin( ), out.end( ), []( const dependency_t& left, const dependency_t& right ) {
			return left.m_tick < right.m_tick;
		} );
	}

	// ---- Replay's clock ------------------------------------------------------------

	std::int32_t Replay::run_tick( std::int32_t server_tick ) const noexcept {
		return anchor_run( ) + ( server_tick - m_start_tick ) - m_shift;
	}

	void Replay::set_strict( bool strict ) {
		if( strict == m_strict )
			return;
		m_strict = strict;
		make_waits( );
	}

	void Replay::make_waits( ) {
		m_holds.erase( std::remove_if( m_holds.begin( ), m_holds.end( ),
		                               []( const replay_hold_t& hold ) {
			                               return hold.m_ticks < 0;
		                               } ),
		               m_holds.end( ) );
		for( std::size_t index = 0; index < m_demo.m_meetings.size( ); ++index ) {
			const track_meeting_t& meeting = m_demo.m_meetings[ index ];
			if( m_strict && !meeting.m_placed )
				continue;
			replay_hold_t hold{ };
			hold.m_wait.m_tick = meeting.m_arrive;
			copy_text( hold.m_wait.m_gate.m_name, sizeof( hold.m_wait.m_gate.m_name ), meeting.m_name );
			copy_text( hold.m_wait.m_target, sizeof( hold.m_wait.m_target ), meeting.m_target );
			copy_text( hold.m_wait.m_input, sizeof( hold.m_wait.m_input ), meeting.m_input );
			hold.m_meeting = static_cast< std::int32_t >( index );
			insert_hold( hold );
		}
		if( m_strict )
			return;
		for( const dependency_t& dependency : m_demo.m_dependencies )
			wait( dependency );
	}

	void Replay::hold( std::int32_t tick, std::int32_t ticks ) {
		replay_hold_t hold{ };
		hold.m_wait.m_tick = tick;
		hold.m_ticks       = ticks;
		insert_hold( hold );
	}

	void Replay::wait( const dependency_t& dependency ) {
		replay_hold_t hold{ };
		hold.m_wait = dependency;
		hold.m_twin = dependency.m_gate.m_kind == demos::gate_kind_t::mover && !dependency.m_target[ 0 ] && has_twin( m_demo, dependency.m_gate );
		insert_hold( hold );
	}

	void Replay::insert_hold( replay_hold_t hold ) {
		const auto at = std::upper_bound( m_holds.begin( ), m_holds.end( ), hold.m_wait.m_tick, []( std::int32_t wanted, const replay_hold_t& one ) {
			return wanted < one.m_wait.m_tick;
		} );
		m_holds.insert( at, hold );
	}

	void Replay::gate_opened( const char* target, const char* class_name, const char* input, std::int32_t server_tick, const char* parameter ) {
		for( replay_hold_t& hold : m_holds ) {
			if( hold.m_open || hold.m_ticks >= 0 )
				continue;
			const dependency_t& wait = hold.m_wait;
			if( hold.m_meeting >= 0 ) {
				if( equal_without_case( target, wait.m_target ) && equal_without_case( input, wait.m_input ) )
					met( hold, server_tick );
				continue;
			}
			bool heard{ };
			if( wait.m_kind == dependency_kind_t::press && wait.m_target[ 0 ] ) {
				// the both-press's logic hears a half (not one let go of): the
				// partner's own comes after this wait, so it is the runner's.
				heard = equal_without_case( target, wait.m_target ) && !std::strstr( input, "Subtract" ) && !std::strstr( input, "False" );
			} else if( wait.m_target[ 0 ] ) {
				heard = hold.m_opened < 0 && equal_without_case( target, wait.m_target ) && equal_without_case( input, wait.m_input );
			} else {
				heard = hold.m_opened < 0 && ( opens( wait.m_gate.m_name, wait.m_gate.m_kind, target, class_name, input, parameter ) ||
				                               moved_to( wait.m_gate, class_name, input, parameter ) );
			}
			if( !heard )
				continue;
			hold.m_opened = server_tick;
			console_detail( "[p2sr] %s: %s came at server tick %d (%s on %s); the run waits for it at run tick %d\n", m_name, wait.m_gate.m_name, server_tick, input, target,
			                wait.m_tick );
		}
	}

	void Replay::met( replay_hold_t& hold, std::int32_t server_tick ) {
		const track_meeting_t& meeting = m_demo.m_meetings[ static_cast< std::size_t >( hold.m_meeting ) ];
		if( m_strict ) {
			hold.m_open = true;
			return;
		}
		// the runner came in last when the partner stood there first: now is
		// the run's runner arrival, so a partner that came later in the run
		// stands on until its own; else the run's meeting.
		const bool         runner_last = hold.m_waited > 2 && meeting.m_runner_meet >= 0;
		const std::int32_t from        = runner_last ? std::max( meeting.m_runner_meet, meeting.m_arrive ) : meeting.m_meet;
		const std::int32_t stand       = runner_last ? std::max( meeting.m_arrive - meeting.m_runner_meet, 0 ) : 0;
		const std::int32_t was         = run_tick( server_tick );
		m_anchor_run                   = from;
		m_start_tick                   = server_tick;
		m_shift                        = 0;
		m_clock_tick                   = from;
		for( replay_hold_t& passed : m_holds ) {
			if( passed.m_wait.m_tick <= from )
				passed.m_open = true;
		}
		// it stands as a tick hold, its wait counted on.
		if( stand > 0 ) {
			hold.m_open  = false;
			hold.m_ticks = hold.m_waited + stand;
		}
		m_catch_from = -1;
		console_detail( "[p2sr] %s: meeting point %s met at server tick %d, at run tick %d: it plays on from run tick %d (arrived at %d, met at %d, the runner's %d), "
		                "standing %d more\n",
		                m_name, meeting.m_name, server_tick, was, from, meeting.m_arrive, meeting.m_meet, meeting.m_runner_meet, stand );
	}

	// a hold is waited at when the run gets to it from before (a run that
	// jumps past it doesn't go back to it).
	const replay_hold_t* Replay::hold_at( std::int32_t tick ) const noexcept {
		for( const replay_hold_t& hold : m_holds ) {
			if( hold.m_wait.m_tick > tick )
				break;
			if( !hold.m_open && ( hold.m_waiting || m_clock_tick <= hold.m_wait.m_tick ) )
				return &hold;
		}
		return nullptr;
	}

	const replay_hold_t* Replay::waiting_at( ) const noexcept {
		for( const replay_hold_t& hold : m_holds ) {
			if( hold.m_waiting && !hold.m_open )
				return &hold;
		}
		return nullptr;
	}

	std::int32_t Replay::held_tick( std::int32_t server_tick ) {
		const std::int32_t tick = run_tick( server_tick );
		for( replay_hold_t& hold : m_holds ) {
			const dependency_t& wait = hold.m_wait;
			if( wait.m_tick > tick )
				break;
			if( hold.m_open || ( !hold.m_waiting && m_clock_tick > wait.m_tick ) )
				continue;
			bool done{ };
			if( hold.m_ticks >= 0 ) {
				done = hold.m_waited >= hold.m_ticks;
			} else if( hold.m_meeting < 0 ) {
				if( wait.m_kind == dependency_kind_t::object && hold.m_opened < 0 && coming( wait.m_gate.m_position, match_reach ) )
					hold.m_opened = server_tick;
				// a both-press's half lasts its window: one long gone needs another.
				const bool lasts = wait.m_window <= 0.0f || server_tick - hold.m_opened <= delay_ticks( wait.m_window );
				done             = hold.m_opened >= 0 && lasts;
			}
			if( done ) {
				hold.m_open = true;
				if( hold.m_waiting )
					console_detail( "[p2sr] %s: goes on from run tick %d after waiting %d ticks there for %s (%d since the anchor)\n", m_name, wait.m_tick, hold.m_waited,
					                hold.m_ticks >= 0 ? "its time" : dependency_name( wait.m_kind ), m_shift );
				continue;
			}
			if( !hold.m_waiting ) {
				hold.m_waiting = true;
				console_detail( "[p2sr] %s: waits at run tick %d (server tick %d) for %s %s\n", m_name, wait.m_tick, server_tick,
				                hold.m_meeting >= 0 ? "meeting point" : hold.m_ticks >= 0 ? "its time"
				                                                                          : dependency_name( wait.m_kind ),
				                wait.m_gate.m_name );
			}
			const std::int32_t more = tick - wait.m_tick;
			m_shift += more;
			m_waited += more;
			hold.m_waited += more;
			m_clock_tick = wait.m_tick;
			return wait.m_tick;
		}
		m_clock_tick = tick;
		return tick;
	}

	std::int32_t Replay::arriving( std::int32_t server_tick, std::int32_t& ticks ) const noexcept {
		ticks = 0;
		if( m_strict || !m_watched.m_known || m_start_tick < 0 )
			return -1;
		const std::int32_t now = run_tick( server_tick );
		for( const replay_hold_t& hold : m_holds ) {
			if( hold.m_meeting < 0 || hold.m_open )
				continue;
			const track_meeting_t& meeting = m_demo.m_meetings[ static_cast< std::size_t >( hold.m_meeting ) ];
			if( meeting.m_arrive <= now || !in_box( meeting.m_runner_box, m_watched.m_position ) )
				return -1;
			ticks = meeting.m_arrive - now;
			// a dependency before it that hasn't come holds the partner there
			// until it catches up (catch_up): it arrives then, or never
			// without the fade (-1).
			for( const replay_hold_t& wait : m_holds ) {
				if( wait.m_wait.m_tick >= meeting.m_arrive )
					break;
				if( wait.m_open || wait.m_meeting >= 0 || wait.m_ticks >= 0 || wait.m_opened >= 0 || wait.m_wait.m_tick < now )
					continue;
				if( !m_sources.m_fade || m_fade_said )
					ticks = -1;
				else if( m_catch_at >= 0 )
					ticks = m_catch_at - server_tick;
				else if( m_catch_from >= 0 )
					ticks = m_catch_from + catch_up_ticks + catch_up_fade_ticks - server_tick;
				else
					ticks = wait.m_wait.m_tick - now + catch_up_ticks + catch_up_fade_ticks;
				break;
			}
			return hold.m_meeting;
		}
		return -1;
	}

	// waiting on a dependency, with the runner in the next meeting point
	// for catch_up_ticks: the partner fades out, is put at its arrival
	// there with what that brings (its portals, what it carries, the waits
	// passed done with), and fades in. never without the fade.
	bool Replay::catch_up( std::int32_t server_tick, std::int32_t tick ) {
		if( m_catch_at >= 0 ) {
			if( server_tick < m_catch_at )
				return false;
			m_catch_at = -1;
			for( const replay_hold_t& hold : m_holds ) {
				if( hold.m_meeting < 0 || hold.m_open || hold.m_wait.m_tick <= tick )
					continue;
				const track_meeting_t& meeting = m_demo.m_meetings[ static_cast< std::size_t >( hold.m_meeting ) ];
				path_t                 path{ };
				if( !path_at( m_demo.m_moments, meeting.m_arrive, path ) )
					break;
				const vector_t to = meeting.m_placed ? meeting.m_place : path.m_position;
				const vector_t still{ };
				if( !m_sources.m_teleport( m_sources.m_context, m_slot, &to, &path.m_angles, &still ) )
					break;
				for( replay_hold_t& passed : m_holds ) {
					if( passed.m_wait.m_tick < meeting.m_arrive )
						passed.m_open = true;
				}
				m_anchor_run = meeting.m_arrive;
				m_start_tick = server_tick;
				m_shift      = 0;
				m_clock_tick = meeting.m_arrive;
				m_player_at  = to;
				console_detail( "[p2sr] %s: caught up from run tick %d to meeting point %s at run tick %d\n", m_name, tick, meeting.m_name, meeting.m_arrive );
				break;
			}
			m_catch_from = -1;
			m_sources.m_fade( m_sources.m_context, m_slot, true );
			return true;
		}

		const replay_hold_t* waiting = waiting_at( );
		if( m_strict || !waiting || waiting->m_meeting >= 0 || waiting->m_ticks >= 0 || !m_watched.m_known ) {
			m_catch_from = -1;
			return false;
		}
		const replay_hold_t* next = nullptr;
		for( const replay_hold_t& hold : m_holds ) {
			if( hold.m_meeting >= 0 && !hold.m_open && hold.m_wait.m_tick > tick ) {
				next = &hold;
				break;
			}
		}
		if( !next || !in_box( m_demo.m_meetings[ static_cast< std::size_t >( next->m_meeting ) ].m_runner_box, m_watched.m_position ) ) {
			m_catch_from = -1;
			return false;
		}
		if( m_catch_from < 0 )
			m_catch_from = server_tick;
		if( server_tick - m_catch_from < catch_up_ticks )
			return false;
		if( !m_sources.m_fade || !m_sources.m_fade( m_sources.m_context, m_slot, false ) ) {
			if( !m_fade_said )
				console_detail( "[p2sr] %s: can't fade the partner, so it doesn't catch up\n", m_name );
			m_fade_said = true;
			return false;
		}
		m_catch_at = server_tick + catch_up_fade_ticks;
		return false;
	}

	void Replay::save_clock( clock_save_t& save ) const {
		save.m_kept       = m_start_tick >= 0;
		save.m_start_tick = m_start_tick;
		save.m_anchor_run = m_anchor_run;
		save.m_shift      = m_shift;
		save.m_waited     = m_waited;
		save.m_clock_tick = m_clock_tick;
		save.m_ended      = m_ended;
		save.m_holds      = m_holds;
	}

	void Replay::load_clock( const clock_save_t& save ) {
		if( !save.m_kept || m_start_tick < 0 )
			return;
		if( m_catch_at >= 0 && m_sources.m_fade )
			m_sources.m_fade( m_sources.m_context, m_slot, true );
		m_start_tick = save.m_start_tick;
		m_anchor_run = save.m_anchor_run;
		m_shift      = save.m_shift;
		m_waited     = save.m_waited;
		m_clock_tick = save.m_clock_tick;
		m_ended      = save.m_ended;
		m_holds      = save.m_holds;
		m_catch_from = m_catch_at = -1;
		m_last_tick               = -1;
		console_detail( "[p2sr] %s: the savestate's clock: run tick %d at server tick %d, %d ticks waited since\n", m_name, anchor_run( ), m_start_tick, m_shift );
	}
}
