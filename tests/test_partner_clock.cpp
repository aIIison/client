#include "demos/demo_entities.h"
#include "demos/demo_gates.h"
#include "recorded_partner/replay.h"
#include "files.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "user_data.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

// the partner's clock (#1425, docs/recorded-partner-plan.md): its track's
// meeting points and dependencies, the anchor, catch up, Strict and
// savestates; and the run's gates, portals and outcomes read from its demos
// (#962, #1004).
namespace p2sr::tests {
	namespace {
		using demos::gate_change_t;
		using demos::gate_kind_t;
		using demos::gate_prop_t;
		using demos::gate_t;

		// feeds a GateTracker one entity's props, packet by packet.
		struct feed_t {
			demos::GateTracker           m_tracker;
			std::vector< gate_change_t > m_changes;
			std::uint8_t                 m_seen{ demos::seen_by_blue };

			void prop( std::int32_t entity, const char* class_name, const char* name, std::uint32_t type, std::int64_t integer, float number = 0.0f, bool baseline = false ) {
				demos::send_prop_t prop{ };
				prop.m_type = type;
				prop.m_name = name;
				demos::prop_value_t value{ };
				value.m_integer = integer;
				value.m_float   = number;
				m_tracker.prop( entity, class_name, prop, value, baseline );
			}
			void text( std::int32_t entity, const char* class_name, const char* name, const char* text, bool baseline = false ) {
				demos::send_prop_t prop{ };
				prop.m_type = demos::prop_string;
				prop.m_name = name;
				demos::prop_value_t value{ };
				copy_text( value.m_text, text );
				m_tracker.prop( entity, class_name, prop, value, baseline );
			}
			void origin( std::int32_t entity, const char* class_name, const vector_t& at ) {
				demos::send_prop_t prop{ };
				prop.m_type = demos::prop_vector;
				prop.m_name = "m_vecOrigin";
				demos::prop_value_t value{ };
				value.m_vector = at;
				m_tracker.prop( entity, class_name, prop, value, false );
			}
			void packet( std::int32_t tick ) {
				m_tracker.packet( tick, m_seen, m_changes );
			}
		};

		const gate_t* find_gate( const std::vector< gate_t >& gates, const char* name, std::size_t nth = 0 ) {
			for( const gate_t& gate : gates ) {
				if( std::strcmp( gate.m_name, name ) == 0 && nth-- == 0 )
					return &gate;
			}
			return nullptr;
		}

		std::size_t count_gates( const std::vector< gate_t >& gates, const char* name ) {
			std::size_t count{ };
			for( const gate_t& gate : gates )
				count += std::strcmp( gate.m_name, name ) == 0 ? 1 : 0;
			return count;
		}

		bool near_tick( std::int32_t tick, std::int32_t expected, std::int32_t slack = 2 ) {
			return tick >= expected - slack && tick <= expected + slack;
		}

		// a door's first value is no change; a later one is; the class
		// baseline handed to it when it comes back into view is passed over
		// (its stale name and sequence aren't a change); a float is rounded.
		bool test_door_changes( ) {
			feed_t      feed;
			const char* door = "CDynamicProp";
			feed.text( 30, door, "m_iName", "", true );  // its class's baseline first
			feed.prop( 30, door, "m_nSequence", demos::prop_int, 2, 0.0f, true );
			feed.text( 30, door, "m_iName", "airlock_1-door1-upper_panel_1" );
			feed.prop( 30, door, "m_nSequence", demos::prop_int, 3 );
			feed.prop( 30, door, "m_flPlaybackRate", demos::prop_float, 0, 0.0f );
			feed.origin( 30, door, { -704.0f, 32.0f, -448.0f } );
			feed.packet( 100 );
			const bool first = feed.m_changes.empty( );

			feed.prop( 30, door, "m_nSequence", demos::prop_int, 1 );
			feed.packet( 110 );
			feed.text( 30, door, "m_iName", "", true );  // back into view
			feed.prop( 30, door, "m_nSequence", demos::prop_int, 2, 0.0f, true );
			feed.packet( 150 );
			feed.prop( 30, door, "m_nSequence", demos::prop_int, 1 );  // a resend of the same value
			feed.packet( 160 );
			feed.prop( 30, door, "m_flPlaybackRate", demos::prop_float, 0, 0.9f );
			feed.packet( 170 );
			const bool changed = feed.m_changes.size( ) == 2 && feed.m_changes[ 0 ].m_tick == 110 && feed.m_changes[ 0 ].m_prop == gate_prop_t::sequence &&
			                     feed.m_changes[ 0 ].m_value == 1 && std::strcmp( feed.m_changes[ 0 ].m_name, "airlock_1-door1-upper_panel_1" ) == 0 &&
			                     feed.m_changes[ 0 ].m_position.m_y == 32.0f && feed.m_changes[ 0 ].m_entity == 30 && feed.m_changes[ 0 ].m_kind == gate_kind_t::door &&
			                     feed.m_changes[ 0 ].m_seen == demos::seen_by_blue && feed.m_changes[ 1 ].m_tick == 170 && feed.m_changes[ 1 ].m_prop == gate_prop_t::playback_rate &&
			                     feed.m_changes[ 1 ].m_value == 1;

			// another class in the same index starts afresh: its first value is no change.
			feed.text( 30, "CBaseAnimating", "m_iName", "team_door-door" );
			feed.prop( 30, "CBaseAnimating", "m_nSequence", demos::prop_int, 4 );
			feed.packet( 180 );
			const bool fresh = feed.m_changes.size( ) == 2;
			if( !( first && changed && fresh ) )
				std::printf( "    door changes: first %d changed %d (%zu) fresh %d\n", first, changed, feed.m_changes.size( ), fresh );
			return first && changed && fresh;
		}

		// a named fizzler turned off and on; an unnamed one, or one whose
		// class baseline alone names it, isn't a gate. a moving part's start
		// and stop.
		bool test_fizzler_and_mover( ) {
			feed_t      feed;
			const char* fizzler = "CTriggerPortalCleanser";
			feed.text( 40, fizzler, "m_iName", "crusher_1_fizzler", true );
			feed.prop( 40, fizzler, "m_bDisabled", demos::prop_int, 1, 0.0f, true );
			feed.text( 40, fizzler, "m_iName", "" );
			feed.prop( 40, fizzler, "m_bDisabled", demos::prop_int, 0 );
			feed.text( 41, fizzler, "m_iName", "fizzler_2" );
			feed.prop( 41, fizzler, "m_bDisabled", demos::prop_int, 0 );
			feed.text( 42, "CFuncMoveLinear", "m_iName", "move_stairs1" );
			feed.prop( 42, "CFuncMoveLinear", "m_movementType", demos::prop_int, 0 );
			feed.packet( 200 );
			feed.prop( 40, fizzler, "m_bDisabled", demos::prop_int, 1 );
			feed.prop( 41, fizzler, "m_bDisabled", demos::prop_int, 1 );
			feed.packet( 210 );
			feed.prop( 41, fizzler, "m_bDisabled", demos::prop_int, 0 );
			feed.prop( 42, "CFuncMoveLinear", "m_movementType", demos::prop_int, 1 );
			feed.packet( 220 );
			feed.prop( 42, "CFuncMoveLinear", "m_movementType", demos::prop_int, 0 );
			feed.packet( 250 );

			const std::vector< gate_t > gates  = demos::gates_from( feed.m_changes );
			const gate_t*               fizz   = find_gate( gates, "fizzler_2" );
			const gate_t*               stairs = find_gate( gates, "move_stairs1" );
			const bool                  ok     = feed.m_changes.size( ) == 4 && gates.size( ) == 2 && fizz && fizz->m_kind == gate_kind_t::fizzler && fizz->m_open == 210 &&
			                fizz->m_close == 220 && stairs && stairs->m_kind == gate_kind_t::mover && stairs->m_open == 220 && stairs->m_close == 250 &&
			                !find_gate( gates, "crusher_1_fizzler" ) && !find_gate( gates, "" );
			if( !ok )
				std::printf( "    fizzler and mover: %zu changes, %zu gates\n", feed.m_changes.size( ), gates.size( ) );
			return ok;
		}

		// a portal placed, placed again elsewhere while up, and gone: each
		// placement is a gate of whose portal it is, closed by the next.
		bool test_portals( ) {
			feed_t      feed;
			const char* portal = "CProp_Portal";
			const auto  handle = []( std::int64_t index ) {
                return index | ( std::int64_t{ 5 } << 11 );
			};
			feed.prop( 50, portal, "m_bActivated", demos::prop_int, 0 );
			feed.prop( 50, portal, "m_bIsPortal2", demos::prop_int, 1 );
			feed.prop( 50, portal, "m_hFiredByPlayer", demos::prop_int, static_cast< std::int64_t >( demos::no_handle ) );
			feed.packet( 300 );
			feed.prop( 50, portal, "m_bActivated", demos::prop_int, 1 );
			feed.prop( 50, portal, "m_hFiredByPlayer", demos::prop_int, handle( 2 ) );
			feed.origin( 50, portal, { 10.0f, 20.0f, 30.0f } );
			feed.packet( 310 );
			feed.origin( 50, portal, { 10.5f, 20.0f, 30.0f } );  // not moved: within a unit
			feed.packet( 320 );
			feed.origin( 50, portal, { 400.0f, 20.0f, 30.0f } );
			feed.packet( 330 );
			feed.prop( 50, portal, "m_bActivated", demos::prop_int, 0 );
			feed.packet( 340 );

			const std::vector< gate_t > gates  = demos::gates_from( feed.m_changes );
			const gate_t*               first  = find_gate( gates, "orange portal 2" );
			const gate_t*               second = find_gate( gates, "orange portal 2", 1 );
			const bool                  ok     = feed.m_changes.size( ) == 3 && gates.size( ) == 2 && first && first->m_open == 310 && first->m_close == 330 &&
			                first->m_owner == 2 && first->m_position.m_x == 10.0f && second && second->m_open == 330 && second->m_close == 340 &&
			                second->m_position.m_x == 400.0f && second->m_kind == gate_kind_t::portal;
			if( !ok )
				std::printf( "    portals: %zu changes, %zu gates\n", feed.m_changes.size( ), gates.size( ) );
			return ok;
		}

		gate_change_t change( std::int32_t tick, std::int32_t entity, const char* name, gate_prop_t prop, std::int64_t value, std::uint8_t seen, const vector_t& at = { } ) {
			gate_change_t made{ };
			made.m_tick   = tick;
			made.m_entity = entity;
			made.m_kind   = gate_kind_t::door;
			made.m_prop   = prop;
			made.m_value  = value;
			copy_text( made.m_name, name );
			made.m_position = at;
			made.m_seen     = seen;
			return made;
		}

		// both demos' changes: the same one within gate_merge_ticks is one,
		// at the earlier tick and seen by both; one demo's alone stays. a
		// door's panels are one gate in their middle, opened by the first
		// and closed by the first to close.
		bool test_merge_and_doors( ) {
			const std::uint8_t           blue = demos::seen_by_blue, orange = demos::seen_by_orange;
			const gate_prop_t            sequence = gate_prop_t::sequence;
			std::vector< gate_change_t > changes{
			    change( 696, 265, "airlock_1-door1-upper_panel_1", sequence, 1, blue, { -704.0f, 32.0f, -448.0f } ),
			    change( 702, 271, "airlock_1-door1-lower_panel_1", sequence, 1, blue, { -704.0f, -32.0f, -576.0f } ),
			    change( 913, 265, "airlock_1-door1-upper_panel_1", sequence, 2, blue ),
			    change( 919, 271, "airlock_1-door1-lower_panel_1", sequence, 2, blue ),
			};
			const std::vector< gate_change_t > other{
			    change( 698, 265, "airlock_1-door1-upper_panel_1", sequence, 1, orange, { -704.0f, 32.0f, -448.0f } ),
			    change( 885, 120, "@exit_door", gate_prop_t::playback_rate, 1, orange, { 1664.0f, -1216.0f, 0.0f } ),
			    change( 1000, 265, "airlock_1-door1-upper_panel_1", sequence, 1, orange ),
			};
			demos::merge_changes( changes, other );
			const bool merged = changes.size( ) == 6 && changes[ 0 ].m_tick == 696 && changes[ 0 ].m_seen == ( blue | orange ) && changes[ 2 ].m_tick == 885 &&
			                    changes[ 2 ].m_seen == orange && changes.back( ).m_tick == 1000;

			const std::vector< gate_t > gates = demos::gates_from( changes );
			const gate_t*               door  = find_gate( gates, "airlock_1-door1" );
			const gate_t*               again = find_gate( gates, "airlock_1-door1", 1 );
			const gate_t*               exit  = find_gate( gates, "@exit_door" );
			const bool                  doors = gates.size( ) == 3 && door && door->m_open == 696 && door->m_close == 913 && door->m_position.m_x == -704.0f &&
			                   door->m_position.m_y == 0.0f && door->m_position.m_z == -512.0f && door->m_seen == ( blue | orange ) && again && again->m_open == 1000 &&
			                   again->m_close == -1 && exit && exit->m_open == 885 && exit->m_kind == gate_kind_t::door && exit->m_seen == orange &&
			                   std::strcmp( demos::gate_kind_name( gate_kind_t::fizzler ), "fizzler" ) == 0;
			if( !( merged && doors ) )
				std::printf( "    merge and doors: merged %d (%zu) doors %d (%zu)\n", merged, changes.size( ), doors, gates.size( ) );
			return merged && doors;
		}

		// a coop demo without gate entities reads to its end with none; one
		// whose packet can't be read is refused.
		bool test_built_demo( ) {
			std::vector< std::uint8_t > demo = demo_bytes( "mp_coop_doors", 200 );
			add_coop_start( demo, 1 );
			coop_packet_t packet{ };
			packet.m_tick        = 100;
			packet.m_server_tick = 1100;
			packet.m_enters      = true;
			packet.m_conditions  = 0;
			add_coop_packet( demo, packet );
			add_frame( demo, 7, 200 );
			std::vector< gate_change_t > changes;
			const bool                   read = demos::read_gate_changes( demo.data( ), demo.size( ), demos::seen_by_blue, changes ) && changes.empty( );

			std::vector< std::uint8_t > broken = demo_bytes( "mp_coop_doors", 200 );
			add_coop_start( broken, 1 );
			add_frame( broken, 2, 100 );
			add_int( broken, 1000 );  // a packet longer than the file
			const bool refused = !demos::read_gate_changes( broken.data( ), broken.size( ), demos::seen_by_blue, changes );
			if( !( read && refused ) )
				std::printf( "    built demo: read %d refused %d\n", read, refused );
			return read && refused;
		}

		// the board demos of the Lasers and Laser Crusher world records, from
		// the client's board download (its demo cache, board_<id>.dem) in the
		// folder P2SR_TEST_DEMOS names; skipped without it (CI has no board
		// demos, and none are committed).
		bool read_board_demo( const std::string& folder, const char* id, std::string& bytes ) {
			return read_file( folder + "/board_" + id + ".dem", bytes, 64u << 20 );
		}

		bool replay_of( const std::string& folder, const char* id, const char* other, std::int32_t slot, recorded_partner::replay_demo_t& demo ) {
			std::string bytes, other_bytes;
			if( !read_board_demo( folder, id, bytes ) || !read_board_demo( folder, other, other_bytes ) ||
			    !recorded_partner::read_replay( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), slot, 0, demo ) )
				return false;
			const auto* other_data = reinterpret_cast< const std::uint8_t* >( other_bytes.data( ) );
			recorded_partner::share_timer( other_data, other_bytes.size( ), demo );
			return recorded_partner::share_gates( other_data, other_bytes.size( ), demo ) && recorded_partner::share_outcomes( other_data, other_bytes.size( ), demo );
		}

		bool test_world_record_demos( ) {
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;
			if( folder.empty( ) || !read_board_demo( folder, "67591", probe ) ) {
				std::printf( "    world record gates: skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return true;
			}

			// Lasers: RealCreative (blue, 67590) and unity (orange, 67591);
			// the partner plays orange, whose demo has the timer.
			recorded_partner::replay_demo_t lasers;
			const bool                      lasers_read = replay_of( folder, "67591", "67590", 1, lasers );
			const std::vector< gate_t >&    gates       = lasers.m_gates;
			const gate_t*                   door1       = find_gate( gates, "airlock_1-door1" );
			const gate_t*                   door2       = find_gate( gates, "airlock_1-door2" );
			const gate_t*                   exit        = find_gate( gates, "@exit_door" );
			const gate_t*                   stairs      = find_gate( gates, "move_stairs1" );
			const gate_t*                   blue1       = find_gate( gates, "blue portal 1" );
			const gate_t*                   blue2       = find_gate( gates, "blue portal 2" );
			const gate_t*                   orange1     = find_gate( gates, "orange portal 1" );
			const std::uint8_t              both        = demos::seen_by_blue | demos::seen_by_orange;
			const bool                      lasers_ok =
			    lasers_read && lasers.m_run_start == 321 && door1 && near_tick( door1->m_open, 680 ) && near_tick( door1->m_close, 897 ) && door1->m_seen == both && door2 &&
			    near_tick( door2->m_open, 945 ) && door2->m_close == -1 && exit && near_tick( exit->m_open, 1348 ) && exit->m_seen == both && stairs &&
			    near_tick( stairs->m_open, 1291 ) && blue1 && near_tick( blue1->m_open, 554 ) && blue1->m_owner == 1 && blue2 && near_tick( blue2->m_open, 604 ) && orange1 &&
			    near_tick( orange1->m_open, 520 ) && orange1->m_owner == 2 && count_gates( gates, "airlock_1-door1" ) == 1 && count_gates( gates, "@exit_door" ) == 1;
			// #964: orange waits at each airlock door, the stairs and the exit
			// door; at the first, long after it opened, and on the ground at
			// 834 before it hops up to it at 841.
			const auto hold = [ & ]( const gate_t* gate ) {
				return gate ? recorded_partner::hold_tick( *gate, lasers.m_moments ) : -1;
			};
			const bool lasers_holds = hold( door1 ) == 834 && near_tick( hold( door2 ), 945 ) && near_tick( hold( stairs ), 1293 ) && near_tick( hold( exit ), 1373 );

			// Laser Crusher: Nate (host, blue, 156180) and Lathil (guest,
			// orange, 156179, without the timer); the partner plays orange.
			recorded_partner::replay_demo_t crusher;
			const bool                      crusher_read = replay_of( folder, "156179", "156180", 1, crusher );
			const gate_t*                   crusher_exit = find_gate( crusher.m_gates, "@exit_door" );
			const bool                      crusher_ok   = crusher_read && crusher.m_run_start == 384 && crusher_exit && crusher_exit->m_open == 885 && crusher_exit->m_open - crusher.m_run_start == 501 &&
			                        crusher_exit->m_seen == both && count_gates( crusher.m_gates, "@exit_door" ) == 1 && find_gate( crusher.m_gates, "orange portal 1" ) &&
			                        !find_gate( crusher.m_gates, "blue portal 1" ) && recorded_partner::hold_tick( *crusher_exit, crusher.m_moments ) == 922;
			if( !( lasers_ok && crusher_ok ) ) {
				for( const recorded_partner::replay_demo_t* demo : { &lasers, &crusher } ) {
					std::printf( "    %s gates (run start %d):\n", demo->m_map, demo->m_run_start );
					for( const gate_t& gate : demo->m_gates )
						std::printf( "      %s %s open %d close %d at %.0f %.0f %.0f owner %d seen %d\n", demos::gate_kind_name( gate.m_kind ), gate.m_name, gate.m_open, gate.m_close,
						             static_cast< double >( gate.m_position.m_x ), static_cast< double >( gate.m_position.m_y ), static_cast< double >( gate.m_position.m_z ),
						             gate.m_owner, gate.m_seen );
				}
			}
			// #965: orange went through blue's second and third pairs of
			// portals (at 790 and 1218), not its first: D1 waits for those.
			recorded_partner::build_track( lasers, nullptr, nullptr, nullptr );
			const auto has = [ & ]( const char* name, std::int32_t open ) {
				return std::any_of( lasers.m_dependencies.begin( ), lasers.m_dependencies.end( ), [ & ]( const recorded_partner::dependency_t& one ) {
					return one.m_kind == recorded_partner::dependency_kind_t::portal && std::strcmp( one.m_gate.m_name, name ) == 0 && near_tick( one.m_gate.m_open, open );
				} );
			};
			const bool lasers_portals = lasers.m_dependencies.size( ) == 4 && has( "blue portal 1", 750 ) && has( "blue portal 2", 777 ) && has( "blue portal 2", 1175 ) &&
			                            has( "blue portal 1", 1141 ) && !has( "blue portal 1", 554 );
			if( !lasers_portals ) {
				for( const recorded_partner::dependency_t& one : lasers.m_dependencies )
					std::printf( "      wait %d %s open %d\n", one.m_tick, one.m_gate.m_name, one.m_gate.m_open );
			}
			if( !lasers_holds )
				std::printf( "    lasers holds: %d %d %d %d\n", hold( door1 ), hold( door2 ), hold( stairs ), hold( exit ) );
			return lasers_ok && lasers_holds && lasers_portals && crusher_ok;
		}

		// #963: where the partner waits for a gate: the last tick before its
		// path comes within gate_reach after the gate opened, never before
		// it opened; not at all when the path doesn't
		// go there or the gate's place isn't known.
		// a gate by name and kind, for a hold.
		gate_t named( const char* name, gate_kind_t kind ) {
			gate_t gate{ };
			copy_text( gate.m_name, name );
			gate.m_kind  = kind;
			gate.m_close = -1;
			return gate;
		}

		// a dependency's wait at the run's tick for gate.
		recorded_partner::dependency_t wait_for( std::int32_t tick, const gate_t& gate ) {
			using recorded_partner::dependency_kind_t;
			recorded_partner::dependency_t wait{ };
			wait.m_tick = tick;
			wait.m_gate = gate;
			wait.m_kind = gate.m_kind == gate_kind_t::portal   ? dependency_kind_t::portal
			              : gate.m_kind == gate_kind_t::pickup ? dependency_kind_t::object
			                                                   : dependency_kind_t::door;
			return wait;
		}

		bool test_hold_tick( ) {
			using namespace recorded_partner;
			std::vector< demos::demo_moment_t > moments;
			for( std::int32_t tick = 0; tick <= 100; ++tick ) {
				demos::demo_moment_t moment{ };
				moment.m_tick     = tick;
				moment.m_position = { -200.0f + 5.0f * static_cast< float >( tick ), 0.0f, 0.0f };
				moments.push_back( moment );
			}
			gate_t door{ };
			copy_text( door.m_name, "@exit_door" );
			door.m_kind     = gate_kind_t::door;
			door.m_open     = 50;
			door.m_position = { 100.0f, 0.0f, 0.0f };
			// already within reach when it opens: as it opens.
			const bool waiting = hold_tick( door, moments ) == 50;
			// coming within reach of it at 55 (x 75), after it opened at 10.
			door.m_position     = { 200.0f, 0.0f, 0.0f };
			door.m_open         = 10;
			const bool reaching = hold_tick( door, moments ) == 54;
			door.m_position     = { 2000.0f, 0.0f, 0.0f };
			const bool away     = hold_tick( door, moments ) == -1;
			door.m_position     = { };
			const bool unknown  = hold_tick( door, moments ) == -1;
			// #964: hopping (up or down from 40) to within reach at 55: the
			// last moment on the ground, 46; none since the opening: as before.
			door.m_position = { 200.0f, 0.0f, 0.0f };
			for( demos::demo_moment_t& moment : moments )
				moment.m_velocity.m_z = moment.m_tick >= 40 && moment.m_tick != 46 ? 200.0f : 0.0f;
			const bool hopping   = hold_tick( door, moments ) == 46;
			door.m_open          = 50;
			const bool no_ground = hold_tick( door, moments ) == 54;
			door.m_open          = 10;
			for( demos::demo_moment_t& moment : moments )
				moment.m_velocity.m_z = 0.0f;
			// #965: the player's portal opens a portal gate: the same one of
			// the pair, on its surface over the run's (#1464); the partner's own
			// doesn't; nor does a portal a pickup or another kind.
			gate_t portal     = door;
			portal.m_kind     = gate_kind_t::portal;
			portal.m_portal   = 2;
			portal.m_position = { 100.0f, 0.0f, 0.0f };
			portal_placed_event_t placed{ };
			placed.m_player      = 0;
			placed.m_portal      = 1;
			placed.m_position    = { 100.0f, 50.0f, 30.0f };
			const bool player    = opens( portal, placed, 1 );
			placed.m_portal      = 0;
			const bool other_one = opens( portal, placed, 1 );
			placed.m_portal      = 1;
			placed.m_player      = 1;
			const bool own       = opens( portal, placed, 1 );
			placed.m_player      = 0;
			placed.m_position    = { 100.0f, 70.0f, 0.0f };
			const bool far       = opens( portal, placed, 1 );
			const bool kinds     = player && !other_one && !own && !far && !opens( door, placed, 1 ) &&
			                   opens( "turret_2", gate_kind_t::pickup, "turret_2", "npc_portal_turret_floor", "Use" ) &&
			                   !opens( "turret_2", gate_kind_t::pickup, "turret_2", "npc_portal_turret_floor", "Disable" ) &&
			                   !opens( "turret_2", gate_kind_t::pickup, "turret_3", "npc_portal_turret_floor", "Use" ) &&
			                   !opens( "blue portal 1", gate_kind_t::portal, "blue portal 1", "prop_portal", "Use" );
			// #964: what opens each kind in our game. #1000: in any case (the
			// game's string pool keeps the first spelling), and a prop exit
			// door's SetAnimation open.
			const gate_kind_t door_kind = gate_kind_t::door, mover = gate_kind_t::mover;
			const char*       airlock = "airlock_1-door1";
			const bool        doors   = opens( "@exit_door", door_kind, "@exit_door", "prop_testchamber_door", "Open" ) &&
			                   opens( "@exit_door", door_kind, "@exit_door", "prop_testchamber_door", "LockOpen" ) &&
			                   !opens( "@exit_door", door_kind, "@exit_door", "prop_testchamber_door", "Close" ) &&
			                   opens( "@exit_door", door_kind, "@exit_door", "prop_testchamber_door", "open" ) &&
			                   opens( "@exit_door", door_kind, "@Exit_Door", "prop_testchamber_door", "OPEN" ) &&
			                   opens( "@exit_door", door_kind, "@exit_door", "prop_dynamic", "SetAnimation", "open" ) &&
			                   !opens( "@exit_door", door_kind, "@exit_door", "prop_dynamic", "SetAnimation", "close" ) &&
			                   !opens( "@exit_door", door_kind, "@exit_door-frame", "prop_dynamic", "SetAnimation", "open" ) &&
			                   !opens( "@exit_door", door_kind, "@exit_door", "prop_dynamic", "SetDefaultAnimation", "open_idle" ) &&
			                   opens( airlock, door_kind, "airlock_1-door1-airlock_player_block", "func_brush", "Disable" ) &&
			                   !opens( airlock, door_kind, "airlock_1-door1-airlock_player_block", "func_brush", "Enable" ) &&
			                   !opens( airlock, door_kind, "airlock_1-door1-push_door", "trigger_push", "Disable" ) &&
			                   !opens( airlock, door_kind, "airlock_1-door2-airlock_player_block", "func_brush", "Disable" ) &&
			                   !opens( airlock, door_kind, "airlock_1-door10-airlock_player_block", "func_brush", "Disable" );
			const bool others = opens( "fizzler", gate_kind_t::fizzler, "fizzler", "trigger_portal_cleanser", "Disable" ) &&
			                    !opens( "fizzler", gate_kind_t::fizzler, "fizzler", "trigger_portal_cleanser", "Enable" ) &&
			                    !opens( "fizzler", gate_kind_t::fizzler, "fizzler-brush", "func_brush", "Disable" ) &&
			                    opens( "move_stairs1", mover, "move_stairs1", "func_movelinear", "Close" ) && opens( "move_stairs1", mover, "move_stairs1", "func_movelinear", "Open" ) &&
			                    opens( "move_stairs1", mover, "move_stairs1", "func_door", "open" ) &&
			                    !opens( "move_stairs1", mover, "move_stairs10", "func_movelinear", "Close" ) &&
			                    !opens( "move_stairs1", mover, "move_stairs1", "func_movelinear", "SetSpeed" ) &&
			                    !opens( "blue portal 1", gate_kind_t::portal, "blue portal 1", "prop_portal", "Open" );
			if( !( waiting && reaching && away && unknown && hopping && no_ground && kinds && doors && others ) )
				std::printf( "    hold tick: waiting %d reaching %d (%d) away %d unknown %d hopping %d no ground %d kinds %d doors %d others %d\n", waiting, reaching, hold_tick( door, moments ), away, unknown,
				             hopping, no_ground, kinds, doors, others );
			return waiting && reaching && away && unknown && hopping && no_ground && kinds && doors && others;
		}

		// a run 100 ticks long from the server's 600: it walks a unit a tick
		// along x, its view's yaw the ticks into the run, crouched from 615.
		recorded_partner::replay_demo_t walking_run( ) {
			recorded_partner::replay_demo_t demo{ };
			for( std::int32_t tick = 600; tick < 700; ++tick ) {
				const float      into = static_cast< float >( tick - 600 );
				demos::usercmd_t command{ };
				command.m_angles  = { 0.0f, into, 0.0f };
				command.m_forward = 1.0f;
				command.m_buttons = tick >= 615 ? button_duck | button_jump : 0u;
				demo.m_commands.push_back( { tick, 0, command } );
				demo.m_moments.push_back( { tick, { into, 0.0f, 0.0f }, { 60.0f, 0.0f, 0.0f }, command.m_angles, 0, 0, tick } );
			}
			demo.m_run_start = 600;
			demo.m_lag       = 0;
			return demo;
		}

		struct hold_rig_t {
			recorded_partner::Replay   m_replay;
			command_source_fn_t        m_source{ };
			void*                      m_source_context{ };
			std::vector< std::string > m_signals;
			bool                       m_moved{ };     // the last move was a teleport
			vector_t                   m_moved_to{ };  // where the last move (a teleport or a placement) put it
			vector_t                   m_velocity{ };  // and with what velocity
			std::uint32_t              m_placements{ };
			std::vector< bool >        m_fades;  // the fades asked for: false out, true in

			explicit hold_rig_t( recorded_partner::replay_demo_t demo = walking_run( ) ) {
				recorded_partner::replay_sources_t sources{ };
				sources.m_set_source = []( void* context, std::int32_t, command_source_fn_t source, void* source_context ) {
					auto& rig            = *static_cast< hold_rig_t* >( context );
					rig.m_source         = source;
					rig.m_source_context = source_context;
					return true;
				};
				sources.m_teleport = []( void* context, std::int32_t, const vector_t* position, const vector_t*, const vector_t* velocity ) {
					auto& rig   = *static_cast< hold_rig_t* >( context );
					rig.m_moved = position != nullptr;
					if( position )
						rig.m_moved_to = *position;
					if( velocity )
						rig.m_velocity = *velocity;
					return true;
				};
				sources.m_place = []( void* context, std::int32_t, const vector_t& position, const vector_t& velocity ) {
					auto& rig      = *static_cast< hold_rig_t* >( context );
					rig.m_moved    = false;
					rig.m_moved_to = position;
					rig.m_velocity = velocity;
					++rig.m_placements;
					return true;
				};
				sources.m_run = []( void* context, const char* command ) {
					static_cast< hold_rig_t* >( context )->m_signals.emplace_back( command );
					return true;
				};
				sources.m_fade = []( void* context, std::int32_t, bool shown ) {
					static_cast< hold_rig_t* >( context )->m_fades.push_back( shown );
					return true;
				};
				sources.m_context = this;
				m_replay.set_sources( sources, "test" );
				recorded_partner::partner_signal_t ping{ };
				ping.m_tick    = 630;
				ping.m_command = "ping";
				demo.m_signals.push_back( ping );
				m_replay.use( demo, 0 );
			}
			player_command_t command( std::int32_t tick ) {
				player_command_t made{ };
				m_source( m_source_context, tick, made );
				return made;
			}
			// the server's ticks from first to last followed, the player on
			// its run.
			void follow( std::int32_t first, std::int32_t last ) {
				for( std::int32_t tick = first; tick <= last; ++tick ) {
					player_state_t player{ };
					player.m_known    = true;
					player.m_position = { static_cast< float >( m_replay.player_tick( tick ) - 600 ), 0.0f, 0.0f };
					m_replay.follow( tick, player, true );
				}
			}
		};

		// #963: the run waits at a hold until its gate opens in our game:
		// still there, with the run's view and crouch, its signals waiting
		// too; then on from there, later by the time waited. a gate open
		// before the run gets there isn't waited for; each start waits again;
		// a hold by ticks lets go by itself.
		bool test_replay_holds( ) {
			using namespace recorded_partner;
			hold_rig_t rig;
			Replay&    replay = rig.m_replay;
			replay.wait( wait_for( 620, named( "@exit_door", gate_kind_t::door ) ) );
			replay.hold( 640, 3 );
			const bool started = replay.start( 1000 ) && rig.m_source;

			// our 1020 is the run's 620: it waits there, five ticks.
			rig.follow( 1000, 1025 );
			const player_command_t still   = rig.command( 1026 );
			const bool             waiting = replay.waited( ) == 5 && replay.player_tick( 1025 ) == 620 && still.m_forward == 0.0f && still.m_angles.m_y == 20.0f &&
			                     still.m_buttons == button_duck && replay.holds( )[ 0 ].m_waiting && replay.holds( )[ 0 ].m_waited == 5;
			replay.gate_opened( "@other_door", "prop_testchamber_door", "Open", 1025 );
			replay.gate_opened( "@exit_door", "prop_testchamber_door", "Close", 1025 );
			const bool other = !replay.holds( )[ 0 ].m_open && replay.holds( )[ 0 ].m_opened == -1;
			replay.gate_opened( "@exit_door", "prop_testchamber_door", "Open", 1025 );
			// on from 621 at our 1026, the ping at the run's 630 at our 1035.
			rig.follow( 1026, 1034 );
			const bool no_ping = rig.m_signals.empty( );
			rig.follow( 1035, 1035 );
			const player_command_t going  = rig.command( 1036 );
			const bool             opened = other && replay.holds( )[ 0 ].m_open && going.m_forward == 1.0f && going.m_angles.m_y == 31.0f && no_ping &&
			                    rig.m_signals.size( ) == 1 && replay.waited( ) == 5;
			// the run's 640 at our 1045: three ticks there by themselves.
			rig.follow( 1036, 1049 );
			const bool timed = replay.waited( ) == 8 && replay.holds( )[ 1 ].m_open && replay.player_tick( 1049 ) == 641;

			// a restart waits again; a gate opened before it gets there isn't waited for.
			const bool again = replay.start( 2000 ) && replay.waited( ) == 0 && !replay.holds( )[ 0 ].m_open && replay.holds( )[ 0 ].m_opened == -1;
			replay.gate_opened( "@exit_door", "prop_testchamber_door", "Open", 2000 );
			rig.follow( 2000, 2030 );
			const bool open_before = replay.waited( ) == 0 && !replay.holds( )[ 0 ].m_waiting && replay.player_tick( 2030 ) == 630;

			if( !( started && waiting && opened && timed && again && open_before ) )
				std::printf( "    replay holds: started %d waiting %d (%d, %.0f %.0f %u) opened %d (%.0f %.0f, %zu signals) timed %d (%d) again %d open before %d (%d)\n",
				             started, waiting, replay.waited( ), static_cast< double >( still.m_forward ), static_cast< double >( still.m_angles.m_y ), still.m_buttons, opened,
				             static_cast< double >( going.m_forward ), static_cast< double >( going.m_angles.m_y ), rig.m_signals.size( ), timed, replay.waited( ), again,
				             open_before, replay.player_tick( 2030 ) );
			return started && waiting && opened && timed && again && open_before;
		}

		// #964: two gates at one hold: it goes on once both are open. waiting,
		// it turns toward the other player near it, a little each tick, and
		// eases back to the run's view once it goes on.
		bool test_two_gates_and_idle( ) {
			using namespace recorded_partner;
			hold_rig_t rig;
			Replay&    replay = rig.m_replay;
			replay.wait( wait_for( 620, named( "airlock_1-door1", gate_kind_t::door ) ) );
			replay.wait( wait_for( 620, named( "fizzler", gate_kind_t::fizzler ) ) );
			player_state_t other{ };
			other.m_known    = true;
			other.m_position = { 20.0f, 100.0f, 0.0f };
			replay.watch( other );
			const bool started = replay.start( 1000 ) && rig.m_source;

			// our 1020 is the run's 620; the run looks at yaw 20 there, the
			// other player is at yaw 90.
			rig.follow( 1000, 1030 );
			const float turning = rig.command( 1031 ).m_angles.m_y;
			replay.gate_opened( "airlock_1-door1-airlock_player_block", "func_brush", "Disable", 1030 );
			rig.follow( 1031, 1100 );
			const player_command_t watching = rig.command( 1101 );
			const bool             one_open = replay.holds( )[ 0 ].m_open && !replay.holds( )[ 1 ].m_open && replay.player_tick( 1100 ) == 620;
			const bool             turned   = turning > 20.0f && turning <= 20.0f + idle_turn * 12.0f && std::fabs( watching.m_angles.m_y - 90.0f ) < 0.01f && watching.m_forward == 0.0f;
			replay.gate_opened( "fizzler", "trigger_portal_cleanser", "Disable", 1100 );
			rig.follow( 1101, 1103 );
			const float easing = rig.command( 1104 ).m_angles.m_y;
			const float run    = static_cast< float >( replay.player_tick( 1103 ) - 600 );
			rig.follow( 1104, 1130 );
			const player_command_t back  = rig.command( 1131 );
			const bool             going = replay.holds( )[ 1 ].m_open && easing > run && easing < 90.0f && back.m_forward == 1.0f &&
			                   back.m_angles.m_y == static_cast< float >( replay.player_tick( 1131 ) - 600 );
			if( !( started && one_open && turned && going ) )
				std::printf( "    two gates and idle: started %d one open %d (%d) turned %d (%.1f %.1f) going %d (%.1f against %.1f, %.1f)\n", started, one_open,
				             replay.player_tick( 1100 ), turned, static_cast< double >( turning ), static_cast< double >( watching.m_angles.m_y ), going,
				             static_cast< double >( easing ), static_cast< double >( run ), static_cast< double >( back.m_angles.m_y ) );
			return started && one_open && turned && going;
		}

		// #1129: placed on its run, a step through a portal is a teleport
		// to its far side, once; every other step a placement.
		bool test_through_portal( ) {
			using namespace recorded_partner;
			recorded_partner::replay_demo_t demo = walking_run( );
			for( demos::demo_moment_t& moment : demo.m_moments ) {
				if( moment.m_tick > 650 )
					moment.m_position.m_x += 950.0f;
			}
			hold_rig_t rig( demo );
			Replay&    replay  = rig.m_replay;
			const bool started = replay.start( 1000 );
			const auto follow  = [ & ]( std::int32_t tick, float x ) {
                player_state_t player{ };
                player.m_known    = true;
                player.m_position = { x, 0.0f, 0.0f };
                return replay.follow( tick, player, false );
			};
			bool walked = true;
			for( std::int32_t tick = 1000; tick <= 1050; ++tick )
				walked = walked && follow( tick, static_cast< float >( tick - 1000 ) ) == follow_t::none && !rig.m_moved;
			const bool through = follow( 1051, 50.0f ) == follow_t::none && rig.m_moved && std::fabs( rig.m_moved_to.m_x - 1001.0f ) < 0.001f && replay.jumps( ) == 1;
			const bool on      = follow( 1052, 1001.0f ) == follow_t::none && !rig.m_moved && std::fabs( rig.m_moved_to.m_x - 1002.0f ) < 0.001f && replay.jumps( ) == 1;
			if( !( started && walked && through && on ) )
				std::printf( "    through a portal: started %d walked %d through %d (%.1f) on %d\n", started, walked, through, static_cast< double >( rig.m_moved_to.m_x ), on );
			return started && walked && through && on;
		}

		// #965, #1129: waiting, the partner never stands in the other player:
		// with them in its spot it is placed beside them, and back on its spot
		// once they are away.
		bool test_wait_clear_of_player( ) {
			using namespace recorded_partner;
			hold_rig_t rig;
			Replay&    replay = rig.m_replay;
			replay.wait( wait_for( 640, named( "@exit_door", gate_kind_t::door ) ) );
			const bool started = replay.start( 1000 ) && rig.m_source;
			rig.follow( 1000, 1045 );
			const auto at = [ & ]( std::int32_t tick, float x ) {
				player_state_t partner{ };
				partner.m_known    = true;
				partner.m_position = { x, 0.0f, 0.0f };
				return replay.follow( tick, partner, true );
			};
			player_state_t other{ };
			other.m_known    = true;
			other.m_position = { 40.0f, 10.0f, 0.0f };
			replay.watch( other );
			const bool beside = at( 1046, 40.0f ) == follow_t::none && !rig.m_moved && rig.m_moved_to.m_x == 40.0f && std::fabs( rig.m_moved_to.m_y + 22.05f ) < 0.001f &&
			                    rig.m_velocity.m_x == 0.0f;
			other.m_position = { 200.0f, 0.0f, 0.0f };
			replay.watch( other );
			const bool back = at( 1047, 40.0f ) == follow_t::none && rig.m_moved_to.m_x == 40.0f && rig.m_moved_to.m_y == 0.0f;
			if( !( started && beside && back ) )
				std::printf( "    wait clear: started %d beside %d (%.2f %.2f) back %d\n", started, beside, static_cast< double >( rig.m_moved_to.m_x ),
				             static_cast< double >( rig.m_moved_to.m_y ), back );
			return started && beside && back;
		}

		// #1004: the console lines that set up an outcome's relay and do it
		// for the player, and the relay's parameter read back.
		bool test_outcome_commands( ) {
			using namespace recorded_partner;
			partner_outcome_t press{ };
			press.m_tick     = 682;
			press.m_kind     = outcome_kind_t::press;
			press.m_entity   = 110;
			press.m_position = { 4040.0f, -470.5f, 160.0f };
			copy_text( press.m_name, sizeof( press.m_name ), "button_fling_1" );
			partner_outcome_t pickup = press;
			pickup.m_kind            = outcome_kind_t::pickup;
			pickup.m_entity          = 49;
			pickup.m_name[ 0 ]       = '\0';
			partner_outcome_t portal = press;
			portal.m_kind            = outcome_kind_t::portal;
			portal.m_entity          = -1;
			const vector_t at{ 1.0f, 2.0f, 3.0f };
			const auto     has = []( const std::string& text, const char* part ) {
                return text.find( part ) != std::string::npos;
			};

			std::string relay, ball, none, quoted, line;
			const bool  relays = relay_command( press, 1, nullptr, at, relay ) && has( relay, R"(FindByNameNearest("button_fling_1",Vector(4040.00,-470.50,160.00),64))" ) &&
			                    has( relay, "OnPressed p2sr_outcome:FireUser4:p2sr 1 110 1:0:-1" ) && has( relay, "OnUnPressed p2sr_outcome:FireUser4:p2sr 1 110 0:0:-1" ) &&
			                    relay_command( pickup, 0, "prop_weighted_cube", at, ball ) &&
			                    has( ball, R"(FindByClassnameNearest("prop_weighted_cube",Vector(1.00,2.00,3.00),32))" ) &&
			                    has( ball, "OnPhysGunPickup p2sr_outcome:FireUser4:p2sr 0 49 1:0:-1" ) && has( ball, "OnPhysGunDrop" ) &&
			                    !relay_command( portal, 1, nullptr, at, none ) && !relay_command( press, 2, nullptr, at, none ) &&
			                    !relay_command( pickup, 0, nullptr, at, none );
			partner_outcome_t bad = press;
			copy_text( bad.m_name, sizeof( bad.m_name ), "a\"b" );
			const bool refused = !relay_command( bad, 1, nullptr, at, quoted ) && !deliver_command( bad, 1, nullptr, at, quoted );

			const auto delivers = [ & ]( outcome_kind_t kind, const char* part ) {
				partner_outcome_t one = kind == outcome_kind_t::pickup || kind == outcome_kind_t::drop ? pickup : press;
				one.m_kind            = kind;
				return deliver_command( one, 1, "prop_weighted_cube", at, line ) && has( line, part ) && has( line, player_script( 1 ) );
			};
			const bool delivered = delivers( outcome_kind_t::press, R"("PressIn","",0,)" ) && delivers( outcome_kind_t::release, R"("PressOut","",0,)" ) &&
			                       delivers( outcome_kind_t::use, R"("Use","",0,)" ) && delivers( outcome_kind_t::pickup, R"("Use","",0,)" ) &&
			                       delivers( outcome_kind_t::drop, R"("ForceDropPhysObjects")" ) && !deliver_command( portal, 1, nullptr, at, line );

			std::int32_t slot{ -1 }, entity{ -1 };
			bool         down{ };
			const bool   heard = relay_heard( "p2sr_outcome", "FireUser4", "p2sr 1 110 1", slot, entity, down ) && slot == 1 && entity == 110 && down &&
			                   relay_heard( "P2SR_OUTCOME", "fireuser4", "p2sr 0 49 0", slot, entity, down ) && slot == 0 && entity == 49 && !down &&
			                   !relay_heard( "other", "FireUser4", "p2sr 1 110 1", slot, entity, down ) &&
			                   !relay_heard( "p2sr_outcome", "FireUser1", "p2sr 1 110 1", slot, entity, down ) &&
			                   !relay_heard( "p2sr_outcome", "FireUser4", "p2sr 2 110 1", slot, entity, down ) &&
			                   !relay_heard( "p2sr_outcome", "FireUser4", "p2sr 1 110 1 2", slot, entity, down ) &&
			                   !relay_heard( "p2sr_outcome", "FireUser4", "p2sr 1 110", slot, entity, down ) &&
			                   !relay_heard( "p2sr_outcome", "FireUser4", nullptr, slot, entity, down );
			if( !( relays && refused && delivered && heard ) )
				std::printf( "    outcome commands: relays %d (%s) refused %d delivered %d (%s) heard %d\n", relays, relay.c_str( ), refused, delivered, line.c_str( ), heard );
			return relays && refused && delivered && heard;
		}

		// #1004, the ten coop world records with board demos
		// (P2SR_TEST_DEMOS): each partner's outcomes read, every one of them
		// after the run's start and in tick order, none of a button the
		// other robot pressed: a floor button's release follows its press.
		bool test_world_record_outcomes( ) {
			using namespace recorded_partner;
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;
			if( folder.empty( ) || !read_board_demo( folder, "184544", probe ) ) {
				std::printf( "    world record outcomes: skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return true;
			}
			struct pair_t {
				const char* m_map;
				const char* m_partner;  // orange's
				const char* m_other;
			};
			constexpr pair_t pairs[]{ { "Doors", "184544", "184545" }, { "Buttons", "111780", "111781" }, { "Lasers", "67591", "67590" }, { "Laser Crusher", "156179", "156180" }, { "Flings", "131850", "131849" }, { "Infinifling", "160257", "160256" }, { "Vertical Flings", "95164", "95163" }, { "Fling Crushers", "124194", "124195" }, { "Bridge Testing", "129453", "129454" }, { "Wall Repulsion", "85067", "85066" } };
			bool             all = true;
			for( const pair_t& pair : pairs ) {
				replay_demo_t               demo;
				const bool                  read    = replay_of( folder, pair.m_partner, pair.m_other, 1, demo );
				bool                        ordered = read && !demo.m_outcomes.empty( );
				std::int32_t                last{ demo.m_run_start };
				std::vector< std::int32_t > down;
				for( const partner_outcome_t& outcome : demo.m_outcomes ) {
					ordered = ordered && outcome.m_tick > demo.m_run_start && outcome.m_tick >= last;
					last    = outcome.m_tick;
					if( outcome.m_kind == outcome_kind_t::press )
						down.push_back( outcome.m_entity );
					else if( outcome.m_kind == outcome_kind_t::release ) {
						const auto pressed = std::find( down.begin( ), down.end( ), outcome.m_entity );
						ordered            = ordered && pressed != down.end( );
						if( pressed != down.end( ) )
							down.erase( pressed );
					}
				}
				if( !ordered ) {
					std::printf( "    world record outcomes: %s read %d, %zu outcomes\n", pair.m_map, read, demo.m_outcomes.size( ) );
					all = false;
				}
			}
			return all;
		}

		// #1009: a use reaches through a pair of portals open then; Buttons'
		// lower race_buttons are used through the floor portals beside them.
		bool test_use_through_portals( ) {
			using namespace recorded_partner;
			const auto portal = []( std::int32_t owner, std::int32_t number, float x, std::int32_t open ) {
				gate_t gate     = named( "portal", gate_kind_t::portal );
				gate.m_owner    = owner;
				gate.m_portal   = number;
				gate.m_position = { x, 0.0f, 0.0f };
				gate.m_open     = open;
				return gate;
			};
			const std::vector< gate_t > gates{ portal( 1, 1, 0.0f, 10 ), portal( 1, 2, 1000.0f, 10 ), portal( 2, 1, 2000.0f, 10 ) };
			const vector_t              eye{ 30.0f, 0.0f, 0.0f };
			const auto                  near = []( float value, float wanted ) {
                return std::fabs( value - wanted ) < 0.01f;
			};
			bool good = near( use_distance( gates, 20, eye, { 1060.0f, 0.0f, 0.0f } ), 90.0f ) &&    // through blue's pair
			            near( use_distance( gates, 5, eye, { 1060.0f, 0.0f, 0.0f } ), 1030.0f ) &&   // not placed yet
			            near( use_distance( gates, 20, eye, { 2050.0f, 0.0f, 0.0f } ), 1080.0f ) &&  // blue's 1 and orange's 1 aren't a pair
			            near( use_distance( gates, 20, eye, { 40.0f, 0.0f, 0.0f } ), 10.0f );        // straight
			if( !good )
				std::printf( "    use through portals: distances\n" );

			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;
			if( folder.empty( ) || !read_board_demo( folder, "111780", probe ) ) {
				std::printf( "    use through portals: Buttons skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return good;
			}
			// the WR's orange uses race_buttons 44 (64 -544 -56) through its
			// floor portal at 1040 and 43 at 1118; blue 50 (64 -224 -56) at
			// 1024 and 59 at 1104.
			const auto used = []( const replay_demo_t& demo, std::int32_t entity ) {
				return std::any_of( demo.m_outcomes.begin( ), demo.m_outcomes.end( ), [ entity ]( const partner_outcome_t& outcome ) {
					return outcome.m_kind == outcome_kind_t::use && outcome.m_entity == entity;
				} );
			};
			replay_demo_t orange, blue;
			const bool    read = replay_of( folder, "111780", "111781", 1, orange ) && replay_of( folder, "111781", "111780", 0, blue );
			if( !read || !used( orange, 44 ) || !used( orange, 43 ) || used( orange, 50 ) || !used( blue, 50 ) || !used( blue, 59 ) || used( blue, 44 ) ) {
				std::printf( "    use through portals: Buttons read %d, orange 44 %d 43 %d, blue 50 %d 59 %d\n", read, used( orange, 44 ), used( orange, 43 ), used( blue, 50 ), used( blue, 59 ) );
				good = false;
			}
			return good;
		}

		// a replay's world for its outcomes: the console lines it runs.
		struct outcome_world_t {
			std::vector< std::string > m_lines;
		};

		recorded_partner::replay_sources_t outcome_sources( outcome_world_t& world ) {
			recorded_partner::replay_sources_t sources{ };
			sources.m_set_source = []( void*, std::int32_t, command_source_fn_t, void* ) {
				return true;
			};
			sources.m_teleport = []( void*, std::int32_t, const vector_t*, const vector_t*, const vector_t* ) {
				return true;
			};
			sources.m_place = []( void*, std::int32_t, const vector_t&, const vector_t& ) {
				return true;
			};
			sources.m_run = []( void* context, const char* line ) {
				static_cast< outcome_world_t* >( context )->m_lines.emplace_back( line );
				return true;
			};
			sources.m_context = &world;
			return sources;
		}

		// #1004, Fling Crushers (P2SR_TEST_DEMOS): the start door opens on
		// two presses of its two wall buttons within 2 s (a counter, each
		// press taken off again 2 s later). The WR's orange made both, on
		// button_fling_1: it slid down the wall past the button, which went
		// down at 682, up at 685 and down again at 688; the door opened at
		// 687. Played back, the partner's path between the guest demo's
		// packets (3 or 4 ticks apart) is smoothed, and it touches the
		// button once. The outcomes name both presses, and none of blue's
		// button_fling_2; the second is done for the partner when our game
		// doesn't make it: the button let go of (PressOut) and pressed again
		// (PressIn), with the partner as the activator, and let go of as it
		// leaves.
		bool test_fling_crushers_outcomes( ) {
			using namespace recorded_partner;
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;
			if( folder.empty( ) || !read_board_demo( folder, "124194", probe ) ) {
				std::printf( "    fling crushers outcomes: skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return true;
			}
			// hero (orange, 124194) and Rex (blue, host, 124195); the partner plays orange.
			replay_demo_t                           demo;
			const bool                              read = replay_of( folder, "124194", "124195", 1, demo );
			const gate_t*                           door = find_gate( demo.m_gates, "transition_exit_doorway_1" );
			std::vector< const partner_outcome_t* > presses;
			bool                                    blue{ };
			for( const partner_outcome_t& outcome : demo.m_outcomes ) {
				if( std::strcmp( outcome.m_name, "button_fling_1" ) == 0 && outcome.m_tick < 700 )
					presses.push_back( &outcome );
				blue = blue || std::strcmp( outcome.m_name, "button_fling_2" ) == 0;
			}
			const auto is = [ & ]( std::size_t index, outcome_kind_t kind, std::int32_t tick ) {
				return index < presses.size( ) && presses[ index ]->m_kind == kind && presses[ index ]->m_tick == tick;
			};
			const bool listed = read && door && door->m_open == 687 && presses.size( ) == 4 && is( 0, outcome_kind_t::press, 682 ) &&
			                    is( 1, outcome_kind_t::release, 685 ) && is( 2, outcome_kind_t::press, 688 ) && is( 3, outcome_kind_t::release, 691 ) && !blue;
			if( !listed ) {
				std::printf( "    fling crushers outcomes: read %d door %d, %zu of button_fling_1, blue's %d:\n", read, door ? door->m_open : -1, presses.size( ), blue );
				for( const partner_outcome_t& outcome : demo.m_outcomes )
					std::printf( "      %d %s %s %d\n", outcome.m_tick, outcome_kind_name( outcome.m_kind ), outcome.m_name, outcome.m_entity );
				return false;
			}

			// played: our game makes the first press and nothing more.
			outcome_world_t        world;
			Replay                 replay;
			constexpr std::int32_t start     = 1000;
			const std::int32_t     run_start = demo.m_run_start;
			const auto             server    = [ & ]( std::int32_t tick ) {
                return start + tick - run_start;
			};
			replay.set_sources( outcome_sources( world ), "test" );
			replay.use( demo, 1 );
			replay.start( start );
			char first[ 48 ];
			std::snprintf( first, sizeof( first ), "p2sr 1 %d 1", presses[ 0 ]->m_entity );
			for( std::int32_t tick = start; tick <= server( 700 ); ++tick ) {
				if( tick == server( 683 ) )
					replay.heard( "p2sr_outcome", "FireUser4", first, tick );
				player_state_t partner{ };
				partner.m_known = true;
				path_t at{ };
				path_at( replay.demo( ).m_moments, replay.player_tick( tick ), at );
				partner.m_position = at.m_position;
				replay.follow( tick, partner, false );
			}
			std::vector< std::string > done;
			bool                       armed{ };
			for( const std::string& line : world.m_lines ) {
				if( line.find( "button_fling_1" ) == std::string::npos )
					continue;
				if( line.find( "AddOutput" ) != std::string::npos )
					armed = true;
				else if( line.find( "PressIn" ) != std::string::npos )
					done.emplace_back( "in" );
				else if( line.find( "PressOut" ) != std::string::npos )
					done.emplace_back( "out" );
			}
			const bool played = armed && presses[ 0 ]->m_landed == server( 683 ) && done.size( ) == 3 && done[ 0 ] == "out" && done[ 1 ] == "in" && done[ 2 ] == "out" &&
			                    presses[ 1 ]->m_delivered == server( 685 + outcome_late ) && presses[ 2 ]->m_delivered == server( 688 + outcome_late ) &&
			                    presses[ 3 ]->m_delivered == server( 691 + outcome_late ) && replay.outcomes_landed( ) == 1;
			if( !played )
				std::printf( "    fling crushers outcomes: armed %d, first landed %d, %zu done, delivered %d %d (%u landed %u delivered %u missed)\n", armed, presses[ 0 ]->m_landed, done.size( ), presses[ 1 ]->m_delivered, presses[ 2 ]->m_delivered, replay.outcomes_landed( ),
				             replay.outcomes_delivered( ), replay.outcomes_missed( ) );
			return played;
		}

		// #1007: a portal of the run's that the player's own shot landed within
		// portal_reach of counts as landed; one that landed elsewhere or not
		// at all is placed for it once outcome_late is past: its own portal
		// of that pair, the prop_portal of its portal gun's linkage group
		// (#1026) or where our game last placed it, moved to the run's place
		// and facing with NewLocation, and counted as done for it. without a
		// portal of that pair to find it is missed.
		bool test_portal_fallback( ) {
			using namespace recorded_partner;
			partner_outcome_t first{ };
			first.m_tick     = 620;
			first.m_kind     = outcome_kind_t::portal;
			first.m_entity   = -1;
			first.m_portal   = 1;
			first.m_position = { 100.0f, 0.0f, 0.0f };
			first.m_angles   = { 0.0f, 90.0f, 0.0f };
			copy_text( first.m_name, sizeof( first.m_name ), "orange portal 1" );
			partner_outcome_t second = first;
			second.m_tick            = 640;
			second.m_portal          = 2;
			second.m_position        = { 200.0f, 0.0f, 64.0f };
			second.m_angles          = { -90.0f, 0.0f, 0.0f };
			copy_text( second.m_name, sizeof( second.m_name ), "orange portal 2" );

			// the decision on its own.
			const own_portal_t none{ };
			const own_portal_t known{ { 260.0f, 0.0f, 64.0f }, true };
			partner_outcome_t  landed = first;
			landed.m_landed           = 1020;
			const bool decided        = portal_lands( first, 0, { 120.0f, 0.0f, 0.0f }, 620 ) && portal_lands( first, 0, { 100.0f, 0.0f, 0.0f }, 620 - outcome_early ) &&
			                     !portal_lands( first, 1, { 100.0f, 0.0f, 0.0f }, 620 ) && !portal_lands( first, 0, { 100.0f, 51.0f, 0.0f }, 620 ) &&
			                     !portal_lands( first, 0, { 100.0f, 0.0f, 0.0f }, 620 + outcome_late + 1 ) && portal_fallback( landed, known, 947 ) == portal_fallback_t::landed &&
			                     portal_fallback( second, known, -1 ) == portal_fallback_t::place && portal_fallback( second, none, -1 ) == portal_fallback_t::no_portal &&
			                     portal_fallback( second, known, 947 ) == portal_fallback_t::linked && portal_fallback( second, none, 947 ) == portal_fallback_t::linked;
			std::string       line, refused;
			partner_outcome_t press = first;
			press.m_kind            = outcome_kind_t::press;
			// as player 1, whichever robot has the controls (#1009).
			const bool commanded = place_portal_command( second, portal_fallback_t::place, known, -1, line ) && line.rfind( "cmd1 script ", 0 ) == 0 &&
			                       line.find( R"(FindByClassnameNearest("prop_portal",Vector(260.00,0.00,64.00),8))" ) != std::string::npos &&
			                       line.find( R"("NewLocation","200.000 0.000 64.000 -90.000 0.000 0.000",0,null,null)" ) != std::string::npos &&
			                       line.find( "p2sr_f" ) == std::string::npos && !place_portal_command( press, portal_fallback_t::place, known, -1, refused ) &&
			                       !place_portal_command( second, portal_fallback_t::no_portal, known, -1, refused ) &&
			                       !place_portal_command( second, portal_fallback_t::linked, known, -1, refused );

			// by its portal gun's linkage group (#1026): the game's own pair,
			// never placed yet (Vertical Flings' orange portal 2 at 751), or
			// with one of the map's own (Bridge Testing's orange 124 and 1093).
			// orange (player 2) holds the gun 60 of linkage 2; blue's pair is
			// linkage 1.
			struct linked_world_t {
				outcome_world_t m_outcomes;
				bool            m_gun{ true };
			} linked_world;
			const entity_fn_t linked_entities = []( void* context, std::int32_t index, server_entity_t& entity ) {
				entity            = { };
				const auto& world = *static_cast< linked_world_t* >( context );
				if( index == 2 ) {
					entity.m_class  = "player";
					entity.m_weapon = world.m_gun ? 60 : -1;
				} else if( index == 60 || index == 61 ) {
					entity.m_class   = "weapon_portalgun";
					entity.m_linkage = index == 60 ? 2 : 1;
				} else if( index == 124 || index == 936 || index == 939 || index == 947 ) {
					entity.m_class   = "prop_portal";
					entity.m_linkage = index == 936 || index == 939 ? 1 : 2;
					entity.m_second  = index == 939 || index == 947;
				} else
					return false;
				return true;
			};
			std::string linked_line;
			const bool  linked = linked_portal( linked_entities, &linked_world, 1, 1 ) == 124 && linked_portal( linked_entities, &linked_world, 1, 2 ) == 947 &&
			                    linked_portal( linked_entities, &linked_world, 0, 2 ) == -1 && linked_portal( nullptr, &linked_world, 1, 2 ) == -1 &&
			                    place_portal_command( second, portal_fallback_t::linked, none, 947, linked_line ) && linked_line.rfind( "cmd1 script ", 0 ) == 0 &&
			                    linked_line.find( R"({::p2sr_o<-p2sr_f(Entities.FindByClassname(null,"prop_portal"),947)})" ) != std::string::npos &&
			                    linked_line.find( R"("NewLocation","200.000 0.000 64.000 -90.000 0.000 0.000",0,null,null)" ) != std::string::npos &&
			                    linked_line.find( "FindByClassnameNearest" ) == std::string::npos && linked_line.size( ) < 512;
			linked_world.m_gun     = false;
			const bool linked_none = linked_portal( linked_entities, &linked_world, 1, 2 ) == -1;
			linked_world.m_gun     = true;

			// our shot's portal far from the run's in its turn: placed for it on
			// the run's tick (#1009).
			const bool off = misplaced( second, 1, { 260.0f, 0.0f, 64.0f }, 640 - outcome_early ) && misplaced( second, 1, { 260.0f, 0.0f, 64.0f }, 640 + outcome_late ) &&
			                 !misplaced( second, 1, { 200.0f, 40.0f, 64.0f }, 640 ) && !misplaced( second, 0, { 260.0f, 0.0f, 64.0f }, 640 ) &&
			                 !misplaced( second, 1, { 260.0f, 0.0f, 64.0f }, 640 + outcome_late + 1 ) && !misplaced( first, 1, { 260.0f, 0.0f, 64.0f }, 620 );

			// played: the first lands by its own shot, the second lands 60
			// units off and is placed for it at once.
			replay_demo_t demo = walking_run( );
			demo.m_outcomes    = { first, second };
			outcome_world_t world;
			Replay          replay;
			replay.set_sources( outcome_sources( world ), "test" );
			replay.use( demo, 1 );
			constexpr std::int32_t start = 1000;
			replay.start( start );
			const auto follow = [ & ]( Replay& played, std::int32_t from, std::int32_t to ) {
				for( std::int32_t tick = from; tick <= to; ++tick ) {
					player_state_t partner{ };
					partner.m_known    = true;
					partner.m_position = { static_cast< float >( played.player_tick( tick ) - 600 ), 0.0f, 0.0f };
					played.follow( tick, partner, false );
				}
			};
			follow( replay, start, start + 20 );
			replay.portal( { 1, 0, { 101.0f, 0.0f, 0.0f }, start + 20 } );
			follow( replay, start + 21, start + 41 );
			replay.portal( { 1, 1, { 260.0f, 0.0f, 64.0f }, start + 41 } );
			// the other player's portal is never taken for its own.
			replay.portal( { 0, 1, { 300.0f, 0.0f, 64.0f }, start + 42 } );
			follow( replay, start + 42, start + 60 );
			const partner_outcome_t& one   = replay.demo( ).m_outcomes[ 0 ];
			const partner_outcome_t& two   = replay.demo( ).m_outcomes[ 1 ];
			std::size_t              moves = 0;
			std::string              moved;
			for( const std::string& made : world.m_lines ) {
				if( made.find( "NewLocation" ) == std::string::npos )
					continue;
				++moves;
				moved = made;
			}
			const bool played = one.m_landed == start + 20 && two.m_landed < 0 && two.m_misplaced && two.m_delivered == start + 42 && moves == 1 &&
			                    moved.find( "Vector(260.00,0.00,64.00)" ) != std::string::npos && replay.outcomes_landed( ) == 1 && replay.outcomes_delivered( ) == 1 &&
			                    replay.outcomes_missed( ) == 0;

			// none of that pair in our game: missed, nothing run.
			replay_demo_t lone = walking_run( );
			lone.m_outcomes    = { second };
			outcome_world_t empty;
			Replay          alone;
			alone.set_sources( outcome_sources( empty ), "test" );
			alone.use( lone, 1 );
			alone.start( start );
			follow( alone, start, start + 60 );
			const bool missed = alone.outcomes_missed( ) == 1 && alone.outcomes_delivered( ) == 0 && empty.m_lines.empty( );

			// never placed in our game: its prop_portal by its gun's linkage
			// group.
			replay_demo_t second_only = walking_run( );
			second_only.m_outcomes    = { second };
			Replay           pair;
			replay_sources_t linked_sources = outcome_sources( linked_world.m_outcomes );
			linked_sources.m_entity         = linked_entities;
			linked_sources.m_context        = &linked_world;
			linked_sources.m_run            = []( void* context, const char* made ) {
                static_cast< linked_world_t* >( context )->m_outcomes.m_lines.emplace_back( made );
                return true;
			};
			pair.set_sources( linked_sources, "test" );
			pair.use( second_only, 1 );
			pair.start( start );
			follow( pair, start, start + 60 );
			const std::vector< std::string >& lines        = linked_world.m_outcomes.m_lines;
			const bool                        found_linked = pair.outcomes_delivered( ) == 1 && pair.outcomes_missed( ) == 0 && lines.size( ) == 1 && lines[ 0 ].find( "prop_portal\"),947)" ) != std::string::npos;
			const bool                        good         = decided && commanded && linked && linked_none && off && played && missed && found_linked;
			if( !good )
				std::printf( "    portal fallback: decided %d commanded %d (%s) linked %d (%s) none %d off %d played %d (landed %d delivered %d, %zu moves) missed %d linked "
				             "played %d\n",
				             decided, commanded, line.c_str( ), linked, linked_line.c_str( ), linked_none, off, played, one.m_landed, two.m_delivered, moves, missed,
				             found_linked );
			return good;
		}

		// #1000, Bridge Testing (P2SR_TEST_DEMOS): the first door
		// (camera_door_7) opens once the laser's socket takes in the ball:
		// the WR's orange carried it through its own portals, the ball's
		// last packet in hand 1528, its end 1531, the door's opening 1535.
		// In our game the first portal of the pair can miss (the conveyor's
		// walls move on their own clock), and the partner is pulled back
		// across the wall at 1530; the ball it held stayed behind, never
		// reached the socket, and the partner waited at 1553 for good. #1004:
		// the held sync puts the ball left behind back in its hands, as the
		// run held it, on the socket's side of the wall. Here the game is a
		// stand-in: our ball where our partner holds it, a portal of its own
		// that doesn't exist, and the door that opens once the ball is at
		// the socket.
		bool test_bridge_testing_ball( ) {
			using namespace recorded_partner;
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;
			if( folder.empty( ) || !read_board_demo( folder, "129453", probe ) ) {
				std::printf( "    bridge testing ball: skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return true;
			}
			// RealCreative (orange, 129453) and Bexc (blue, host, 129454).
			replay_demo_t demo;
			const bool    read = replay_of( folder, "129453", "129454", 1, demo );
			const gate_t* door = find_gate( demo.m_gates, "camera_door_7-security_3_door_right" );
			const auto    ball = std::find_if( demo.m_held.begin( ), demo.m_held.end( ), []( const partner_held_t& one ) {
                return one.m_from >= 1500 && one.m_from <= 1510;
            } );
			const bool    run  = read && door && door->m_open == 1535 && ball != demo.m_held.end( ) && ball->m_to == 1531 && !ball->m_path.empty( ) &&
			                 ball->m_path.back( ).m_tick == 1528 && door->m_open - ball->m_to <= 4;
			if( !run ) {
				std::printf( "    bridge testing ball: run %d (%d, %d)\n", run, door ? door->m_open : -1, ball != demo.m_held.end( ) ? ball->m_to : -1 );
				return false;
			}

			// the game: our ball, entity 32, and our partner.
			struct world_t {
				vector_t     m_ball{ };
				vector_t     m_partner{ };
				std::int32_t m_teleports{ };  // moved by a pull-back
				std::int32_t m_moves{ };      // the ball moved
			} world;
			const vector_t   socket{ -1936.0f, -1481.0f, -224.0f };
			replay_sources_t sources{ };
			sources.m_set_source = []( void*, std::int32_t, command_source_fn_t, void* ) {
				return true;
			};
			sources.m_teleport = []( void* context, std::int32_t, const vector_t* position, const vector_t*, const vector_t* ) {
				auto& game = *static_cast< world_t* >( context );
				if( position ) {
					game.m_partner = *position;
					++game.m_teleports;
				}
				return true;
			};
			sources.m_place = []( void*, std::int32_t, const vector_t&, const vector_t& ) {
				return true;
			};
			sources.m_entity = []( void* context, std::int32_t index, server_entity_t& entity ) {
				if( index != 32 )
					return false;
				entity            = { };
				entity.m_class    = "prop_weighted_cube";
				entity.m_position = static_cast< world_t* >( context )->m_ball;
				return true;
			};
			sources.m_move = []( void* context, std::int32_t index, const vector_t* position, const vector_t*, const vector_t* ) {
				auto& game = *static_cast< world_t* >( context );
				if( index != 32 || !position )
					return false;
				game.m_ball = *position;
				++game.m_moves;
				return true;
			};
			sources.m_context = &world;
			build_track( demo, nullptr, nullptr, nullptr );
			const partner_held_t held = *ball;
			Replay               replay;
			replay.set_sources( sources, "test" );
			replay.use( demo, 1 );
			const std::vector< demos::demo_moment_t >& moments   = replay.demo( ).m_moments;
			const std::int32_t                         run_start = replay.demo( ).m_run_start;
			const std::int32_t                         start     = 1000;
			replay.start( start );

			// our partner follows its run up to its portal, our ball in its
			// hands where the run's was; at the run's jump through the portal
			// it stays at the wall, the ball with it, until it is pulled back;
			// from there it walks its run.
			const auto distance = []( const vector_t& one, const vector_t& other ) {
				return std::hypot( one.m_x - other.m_x, one.m_y - other.m_y, one.m_z - other.m_z );
			};
			const auto ticks = [ & ]( std::int32_t tick ) {
				return start + tick - run_start;
			};
			float        before{ -1.0f };
			bool         door_open{ };
			std::int32_t went_on{ -1 };
			for( std::int32_t tick = ticks( 1500 ); tick <= ticks( 1700 ); ++tick ) {
				path_t at{ };
				path_at( moments, replay.player_tick( tick ), at );
				if( world.m_teleports > 0 )
					world.m_partner = at.m_position;
				else if( replay.player_tick( tick ) <= 1528 ) {
					world.m_partner = at.m_position;
					// rolling to the partner as in the run, then in its hands.
					for( const std::vector< demos::demo_moment_t >* points : { &held.m_coming, &held.m_path } ) {
						for( const demos::demo_moment_t& point : *points ) {
							if( point.m_tick <= replay.player_tick( tick ) )
								world.m_ball = point.m_position;
						}
					}
					before = distance( world.m_ball, socket );
				}
				player_state_t partner{ };
				partner.m_known    = true;
				partner.m_position = world.m_partner;
				replay.follow( tick, partner, false );
				if( !door_open && distance( world.m_ball, socket ) < 128.0f ) {
					door_open = true;
					replay.gate_opened( "camera_door_7-security_3_door_right", "func_door", "Open", tick );
					replay.gate_opened( "camera_door_7-security_3_door_left", "func_door", "Open", tick );
					replay.gate_opened( "camera_door_7-trigger_hurt_door", "trigger_portal_cleanser", "Disable", tick );
				}
				if( went_on < 0 && replay.player_tick( tick ) > 1565 )
					went_on = tick;
			}
			const bool carried = before > 500.0f && world.m_teleports == 1 && world.m_moves == 1 && door_open && went_on > 0 && went_on - ticks( 1565 ) < 120;
			if( !carried )
				std::printf( "    bridge testing ball: %.0f before, %d teleports, %d moves, the ball %.0f from the socket, door %d, went on %d\n", static_cast< double >( before ),
				             world.m_teleports, world.m_moves, static_cast< double >( distance( world.m_ball, socket ) ), door_open, went_on );
			return carried;
		}

		// #1009: a portal the client moved to a portal gate's place with
		// NewLocation (a driven player's portal placed for it, #1007) opens
		// the partner's hold there as a shot would; one elsewhere, another
		// input or another class doesn't.
		// #1009: Buttons' dropper cube comes some ticks later in our game than
		// in the run; at the run's pickup ours, in the run's own index, is
		// still 226 units above. it is put where the run took it and picked
		// up for the partner.
		bool test_pickup_comes_later( ) {
			using namespace recorded_partner;
			partner_outcome_t pickup{ };
			pickup.m_tick      = 630;
			pickup.m_kind      = outcome_kind_t::pickup;
			pickup.m_entity    = 32;
			pickup.m_position  = { 30.0f, 0.0f, 64.0f };
			pickup.m_landed    = -1;
			pickup.m_delivered = -1;
			struct world_t {
				outcome_world_t m_outcomes;
				vector_t        m_cube{ 30.0f, 0.0f, 290.0f };
				std::int32_t    m_moves{ };
			} world;
			replay_sources_t sources = outcome_sources( world.m_outcomes );
			sources.m_entity         = []( void* context, std::int32_t index, server_entity_t& entity ) {
                if( index != 32 )
                    return false;
                entity            = { };
                entity.m_class    = "prop_weighted_cube";
                entity.m_position = static_cast< world_t* >( context )->m_cube;
                return true;
			};
			sources.m_move = []( void* context, std::int32_t index, const vector_t* position, const vector_t*, const vector_t* ) {
				auto& game = *static_cast< world_t* >( context );
				if( index != 32 || !position )
					return false;
				game.m_cube = *position;
				++game.m_moves;
				return true;
			};
			sources.m_run = []( void* context, const char* line ) {
				static_cast< world_t* >( context )->m_outcomes.m_lines.emplace_back( line );
				return true;
			};
			sources.m_context  = &world;
			replay_demo_t demo = walking_run( );
			demo.m_outcomes    = { pickup };
			Replay replay;
			replay.set_sources( sources, "test" );
			replay.use( demo, 1 );
			constexpr std::int32_t start = 1000;
			replay.start( start );
			for( std::int32_t tick = start; tick <= start + 50; ++tick ) {
				player_state_t partner{ };
				partner.m_known    = true;
				partner.m_position = { static_cast< float >( replay.player_tick( tick ) - 600 ), 0.0f, 0.0f };
				replay.follow( tick, partner, false );
			}
			const auto               used = std::any_of( world.m_outcomes.m_lines.begin( ), world.m_outcomes.m_lines.end( ), []( const std::string& line ) {
                return line.find( R"("Use","",0,)" ) != std::string::npos && line.find( "Vector(30.00,0.00,64.00)" ) != std::string::npos;
            } );
			const partner_outcome_t& done = replay.demo( ).m_outcomes[ 0 ];
			const bool               good = world.m_moves >= 1 && done.m_delivered >= 0 && !done.m_missed && used;
			if( !good )
				std::printf( "    pickup comes later: %d moves, delivered %d, missed %d, used %d, %zu lines\n", world.m_moves, done.m_delivered, done.m_missed, used,
				             world.m_outcomes.m_lines.size( ) );
			return good;
		}

		// #1026: a shot of its own waits while the other player is going into
		// its pair (Doors' orange portal 2 at 564: our shot a tick early, blue
		// falling into the floor portal it moves), until they are through or
		// shot_wait_most ticks; then fired with the run's view. a shot with
		// the other player clear, or with a pair not both placed, goes at
		// once.
		bool test_shot_waits( ) {
			using namespace recorded_partner;
			const vector_t floor{ 0.0f, 0.0f, 0.0f };
			player_state_t falling{ };
			falling.m_known       = true;
			falling.m_position    = { 0.0f, 0.0f, 40.0f };
			falling.m_velocity    = { 0.0f, 0.0f, -600.0f };
			player_state_t rising = falling;
			rising.m_velocity     = { 0.0f, 0.0f, 600.0f };
			player_state_t far    = falling;
			far.m_position        = { 0.0f, 0.0f, 200.0f };
			// Doors' blue at 562, its feet in orange's floor portal 2.
			player_state_t doors{ };
			doors.m_known    = true;
			doors.m_position = { -9789.7f, -982.0f, -33.8f };
			doors.m_velocity = { -262.7f, -1.7f, -302.6f };
			const vector_t doors_portal{ -9788.8f, -992.0f, 0.0f };
			const bool     judged = going_into( falling, floor ) && !going_into( rising, floor ) && !going_into( far, floor ) && going_into( doors, doors_portal ) &&
			                    !going_into( player_state_t{ }, floor );

			// a run with orange's portal 2 shot at its 650 (a tick's press),
			// the run's portal landing at landing (-1 none heard).
			const auto shot_run = []( std::int32_t landing ) {
				replay_demo_t demo = walking_run( );
				demo.m_commands[ 50 ].m_command.m_buttons |= button_attack2;
				if( landing >= 0 ) {
					partner_outcome_t portal{ };
					portal.m_tick   = landing;
					portal.m_kind   = outcome_kind_t::portal;
					portal.m_entity = -1;
					portal.m_portal = 2;
					demo.m_outcomes.push_back( portal );
				}
				return demo;
			};
			const auto played = [ & ]( const player_state_t& other, bool placed, std::int32_t through, std::vector< std::int32_t >& fired, std::int32_t landing = -1 ) {
				hold_rig_t rig( shot_run( landing ) );
				rig.m_replay.start( 1000 );
				if( placed )
					rig.m_replay.portal( { 0, 0, { 500.0f, 0.0f, 0.0f }, 1001 } );
				rig.m_replay.portal( { 0, 1, floor, 1001 } );
				// through: out of the other portal, away from it.
				player_state_t gone = other;
				gone.m_position     = { 500.0f, 0.0f, 0.0f };
				gone.m_velocity     = { 0.0f, 0.0f, 600.0f };
				for( std::int32_t tick = 1045; tick <= 1060; ++tick ) {
					rig.m_replay.watch( tick < through ? other : gone );
					const player_command_t made = rig.command( tick );
					// a batch's older command again
					const player_command_t again = rig.command( tick );
					if( ( made.m_buttons & button_attack2 ) != 0 && ( again.m_buttons & button_attack2 ) != 0 && made.m_angles.m_y == 50.0f )
						fired.push_back( tick );
				}
			};
			// going into the portal that stays (portal 1): out of the new one,
			// which lands no earlier than the run's (Infinifling's 761), and
			// fires at once when the run's lands on the next tick (Lasers').
			player_state_t staying = falling;
			staying.m_position     = { 500.0f, 0.0f, 40.0f };
			std::vector< std::int32_t > through, capped, clear, unplaced, stays, lands, next;
			played( falling, true, 1052, through );
			played( falling, true, 1100, capped );
			played( far, true, 1100, clear );
			played( falling, false, 1100, unplaced );
			played( staying, true, 1100, stays );
			played( staying, true, 1100, lands, 653 );
			played( staying, true, 1100, next, 651 );
			const bool waited = through == std::vector< std::int32_t >{ 1052 } && capped == std::vector< std::int32_t >{ 1050 + shot_wait_most } &&
			                    clear == std::vector< std::int32_t >{ 1050 } && unplaced == std::vector< std::int32_t >{ 1050 } && stays == std::vector< std::int32_t >{ 1050 } &&
			                    lands == std::vector< std::int32_t >{ 1052 } && next == std::vector< std::int32_t >{ 1050 };
			if( !( judged && waited ) )
				std::printf( "    shot waits: judged %d, fired at %d %d %d %d %d %d %d\n", judged, through.empty( ) ? -1 : through[ 0 ], capped.empty( ) ? -1 : capped[ 0 ],
				             clear.empty( ) ? -1 : clear[ 0 ], unplaced.empty( ) ? -1 : unplaced[ 0 ], stays.empty( ) ? -1 : stays[ 0 ], lands.empty( ) ? -1 : lands[ 0 ],
				             next.empty( ) ? -1 : next[ 0 ] );
			return judged && waited;
		}

		// #1026: a catch in flight waits for the world's object. Bridge
		// Testing's orange catches a ball_fake at 1724 that the map flings
		// across the room every 300 ticks; out of step with the map's cycle,
		// ours isn't there. the replay waits, standing, before the catch
		// until one of ours is near where the run's object was, then goes
		// on; an object at rest, one moved a little, or one near the player
		// (pushed by it) is no catch. the wait stays when the player's holds
		// are cleared.
		// #1032: Bridge Testing's ball comes on a cycle of the map's own, so
		// ours of its name is put on the run's flight where the run's kept
		// flight starts; nothing is moved when ours is there already.
		bool test_ball_flight( ) {
			using namespace recorded_partner;
			// the ball it catches at 690 flies from 630, 10 units a tick
			// (600 a second) along -y, a packet every 3 ticks.
			partner_held_t ball{ };
			ball.m_entity = 109;
			ball.m_from   = 690;
			ball.m_to     = 695;
			ball.m_moved  = 688;
			for( std::int32_t tick = 630; tick <= 688; tick += 3 ) {
				demos::demo_moment_t place{ };
				place.m_tick     = tick;
				place.m_position = { 95.0f, 600.0f - static_cast< float >( tick - 630 ) * 10.0f, 40.0f };
				ball.m_coming.push_back( place );
			}
			demos::demo_moment_t in_hand{ };
			in_hand.m_tick     = 690;
			in_hand.m_position = { 95.0f, 0.0f, 40.0f };
			ball.m_path.push_back( in_hand );
			copy_text( ball.m_name, sizeof( ball.m_name ), "ball_fake" );
			replay_demo_t demo = walking_run( );
			demo.m_held        = { ball };

			demos::demo_moment_t start{ };
			vector_t             velocity{ };
			const bool           started = flight_start( demo, ball, start, velocity ) && start.m_tick == 630 && std::fabs( velocity.m_x ) < 0.5f &&
			                     std::fabs( velocity.m_y + 600.0f ) < 0.5f && std::fabs( velocity.m_z ) < 0.5f;
			partner_held_t unnamed = ball;
			unnamed.m_name[ 0 ]    = '\0';
			const bool needs_name  = !flight_start( demo, unnamed, start, velocity );

			// the game: ours, entity 50, waits at the pit's edge or already
			// flies in step.
			struct flight_world_t {
				vector_t     m_ball{ };
				std::int32_t m_moves{ };
				std::int32_t m_moved_at{ -1 };
				vector_t     m_velocity{ };
			};
			const auto play = [ & ]( const vector_t& ours, flight_world_t& world ) {
				world.m_ball = ours;
				replay_sources_t sources{ };
				sources.m_context    = &world;
				sources.m_set_source = []( void*, std::int32_t, command_source_fn_t, void* ) {
					return true;
				};
				sources.m_teleport = []( void*, std::int32_t, const vector_t*, const vector_t*, const vector_t* ) {
					return true;
				};
				sources.m_place = []( void*, std::int32_t, const vector_t&, const vector_t& ) {
					return true;
				};
				sources.m_entity = []( void* context, std::int32_t index, server_entity_t& entity ) {
					if( index != 50 )
						return false;
					entity            = { };
					entity.m_class    = "prop_weighted_cube";
					entity.m_name     = "Ball_Fake";
					entity.m_position = static_cast< flight_world_t* >( context )->m_ball;
					return true;
				};
				sources.m_move = []( void* context, std::int32_t index, const vector_t* position, const vector_t*, const vector_t* moved ) {
					auto& game = *static_cast< flight_world_t* >( context );
					if( index != 50 || !position || !moved )
						return false;
					game.m_ball     = *position;
					game.m_velocity = *moved;
					++game.m_moves;
					return true;
				};
				Replay replay;
				replay.set_sources( sources, "test" );
				replay.use( demo, 0 );
				replay.start( 1000 );
				for( std::int32_t at = 1000; at <= 1000 + 120; ++at ) {
					player_state_t partner{ };
					partner.m_known    = true;
					partner.m_position = { static_cast< float >( replay.player_tick( at ) - 600 ), 0.0f, 0.0f };

					const std::int32_t moves = world.m_moves;
					replay.follow( at, partner, false );
					if( world.m_moves != moves && world.m_moved_at < 0 )
						world.m_moved_at = replay.player_tick( at );
				}
			};
			flight_world_t waiting;
			play( { -768.0f, -181.0f, 37.0f }, waiting );
			const bool flown = waiting.m_moves == 1 && waiting.m_moved_at == 630 && std::fabs( waiting.m_ball.m_y - 600.0f ) < 0.5f &&
			                   std::fabs( waiting.m_velocity.m_y + 600.0f ) < 0.5f;
			flight_world_t in_step;
			play( { 95.0f, 610.0f, 40.0f }, in_step );
			const bool left_alone = in_step.m_moves == 0;

			// the WR runs (P2SR_TEST_DEMOS): Bridge Testing's ball_fake,
			// caught by orange at 1724, has a named flight to put ours on.
			bool              runs   = true;
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;
			if( !folder.empty( ) && read_board_demo( folder, "129453", probe ) ) {
				replay_demo_t run;
				runs = replay_of( folder, "129453", "129454", 1, run );

				const auto caught = std::find_if( run.m_held.begin( ), run.m_held.end( ), []( const partner_held_t& one ) {
					return one.m_from >= 1715 && one.m_from <= 1730;
				} );

				runs = runs && caught != run.m_held.end( ) && std::strcmp( caught->m_name, "ball_fake" ) == 0 && flight_start( run, *caught, start, velocity ) && start.m_tick < caught->m_from;
				if( runs )
					std::printf( "    ball flight: ball_fake caught at %d flies from run tick %d at %.0f %.0f %.0f\n", caught->m_from, start.m_tick,
					             static_cast< double >( start.m_position.m_x ), static_cast< double >( start.m_position.m_y ),
					             static_cast< double >( start.m_position.m_z ) );
			} else
				std::printf( "    ball flight: the WR run skipped (P2SR_TEST_DEMOS has no board demos)\n" );

			const bool all = started && needs_name && flown && left_alone && runs;
			if( !all )
				std::printf( "    ball flight: started %d named %d flown %d (%d moves at %d) left alone %d runs %d\n", started, needs_name, flown, waiting.m_moves,
				             waiting.m_moved_at, left_alone, runs );
			return all;
		}

		// #1032: presses made together with the other player's. a lever this
		// player pressed (its use at 640, it swung at 643 and back by 700)
		// pairs with the other's that swung at 650; the played replay
		// presses again when its own doesn't move, and again when the
		// other's moves too late.
		bool test_press_together( ) {
			using namespace recorded_partner;
			replay_demo_t demo = walking_run( );
			for( demos::demo_usercmd_t& command : demo.m_commands ) {
				if( command.m_tick == 640 )
					command.m_command.m_buttons |= button_use;
			}
			demos::gate_t own{ };
			copy_text( own.m_name, sizeof( own.m_name ), "lever_a-knob" );
			own.m_kind     = demos::gate_kind_t::mover;
			own.m_open     = 643;
			own.m_close    = 700;
			own.m_position = { 60.0f, 0.0f, 60.0f };

			demos::gate_t other = own;
			copy_text( other.m_name, sizeof( other.m_name ), "lever_b-knob" );
			other.m_open     = 650;
			other.m_close    = 705;
			other.m_position = { 900.0f, 0.0f, 60.0f };

			demos::gate_t door = other;
			copy_text( door.m_name, sizeof( door.m_name ), "exit_door" );
			door.m_open  = 655;
			door.m_close = -1;
			demo.m_gates = { own, other, door };
			std::vector< press_pair_t > pairs;
			press_pairs( demo, pairs );
			const bool paired = pairs.size( ) == 1 && std::strcmp( pairs[ 0 ].m_own.m_name, "lever_a-knob" ) == 0 && std::strcmp( pairs[ 0 ].m_other.m_name, "lever_b-knob" ) == 0 &&
			                    pairs[ 0 ].m_use == 640 && pairs[ 0 ].m_theirs;
			std::string command;
			const bool  line = press_command( "lever_a-knob", command ) && command == R"(cmd1 script {EntFire("lever_a-knob","Open","",0,null)})" && !press_command( "a\"b", command );
			// the other's first: a step hold before its use, for the other's.
			replay_demo_t first = demo;

			first.m_gates[ 1 ].m_open  = 636;
			first.m_gates[ 1 ].m_close = 691;
			build_track( first, nullptr, nullptr, nullptr );
			const bool waits = std::any_of( first.m_dependencies.begin( ), first.m_dependencies.end( ), []( const dependency_t& wait ) {
				return wait.m_kind == dependency_kind_t::press && std::strcmp( wait.m_gate.m_name, "lever_b-knob" ) == 0 && wait.m_tick < 640;
			} );

			// the game: our levers 70 and 71; a press (Open) swings ours.
			struct lever_world_t {
				// the levers' pitches, the run tick the other's swings at, the run
				// ticks ours was pressed again at and the last run tick it got to.
				float                       m_own{ };
				float                       m_other{ };
				std::int32_t                m_other_at{ -1 };
				std::int32_t                m_now{ };
				std::vector< std::int32_t > m_presses;
				std::int32_t                m_last{ };
			};
			const auto play = [ & ]( std::int32_t other_at, bool own_moves, lever_world_t& world, bool held = false, const replay_demo_t* run = nullptr ) {
				world.m_other_at = other_at;
				replay_sources_t sources{ };
				sources.m_context    = &world;
				sources.m_set_source = []( void*, std::int32_t, command_source_fn_t, void* ) {
					return true;
				};
				sources.m_teleport = []( void*, std::int32_t, const vector_t*, const vector_t*, const vector_t* ) {
					return true;
				};
				sources.m_place = []( void*, std::int32_t, const vector_t&, const vector_t& ) {
					return true;
				};
				sources.m_entity = []( void* context, std::int32_t index, server_entity_t& entity ) {
					auto& game = *static_cast< lever_world_t* >( context );
					if( index != 70 && index != 71 )
						return false;
					entity          = { };
					entity.m_class  = "func_door_rotating";
					entity.m_name   = index == 70 ? "lever_a-knob" : "LEVER_B-knob";
					entity.m_angles = { index == 70 ? game.m_own : game.m_other, 180.0f, 0.0f };
					return true;
				};
				sources.m_run = []( void* context, const char* text ) {
					auto& game = *static_cast< lever_world_t* >( context );
					if( std::strstr( text, "\"lever_a-knob\",\"Open\"" ) ) {
						game.m_presses.push_back( game.m_now );
						game.m_own = 20.0f;
					}
					return true;
				};
				replay_demo_t played = run ? *run : demo;

				Replay replay;
				replay.set_sources( sources, "test" );
				replay.use( played, 0 );
				if( held )
					replay.wait( wait_for( 645, own ) );
				replay.start( 1000 );
				for( std::int32_t at = 1000; at <= 1000 + 99; ++at ) {
					world.m_now = replay.player_tick( at );
					if( own_moves && world.m_now == 643 )
						world.m_own = 20.0f;
					if( world.m_now == world.m_other_at )
						world.m_other = 20.0f;
					// both swing back 30 ticks after.
					if( world.m_now == 676 && world.m_presses.empty( ) )
						world.m_own = 0.0f;
					player_state_t partner{ };
					partner.m_known    = true;
					partner.m_position = { static_cast< float >( world.m_now - 600 ), 0.0f, 0.0f };
					replay.follow( at, partner, false );
					world.m_last = std::max( world.m_last, world.m_now );
				}
			};
			lever_world_t in_step;
			play( 650, true, in_step );
			lever_world_t stuck;
			play( 650, false, stuck );
			lever_world_t late;
			play( 680, true, late );
			// waiting at 645 for its own lever, the run's clock stops; it is
			// pressed again all the same, its clock stopped there.
			lever_world_t waiting;
			play( 650, false, waiting, true );
			// with no press of its own (the other robot's levers), a hold on a
			// twin lever ends when it starts to move, no input heard.
			replay_demo_t unpressed = demo;
			for( demos::demo_usercmd_t& recorded : unpressed.m_commands )
				recorded.m_command.m_buttons &= ~button_use;
			lever_world_t watched;
			play( 650, true, watched, true, &unpressed );
			const bool played = in_step.m_presses.empty( ) && stuck.m_presses.size( ) == 1 && stuck.m_presses[ 0 ] == 647 && late.m_presses.size( ) == 1 &&
			                    late.m_presses[ 0 ] >= 680 && late.m_presses[ 0 ] <= 682 &&
			                    waiting.m_presses.size( ) == 1 && waiting.m_presses[ 0 ] >= 645 && waiting.m_presses[ 0 ] <= 646 &&
			                    watched.m_presses.empty( ) && watched.m_last >= 690;

			// the WR runs (P2SR_TEST_DEMOS): Bridge Testing's two end levers
			// pair up in orange's demo, and nothing else does.
			bool              runs   = true;
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;
			if( !folder.empty( ) && read_board_demo( folder, "129453", probe ) ) {
				struct run_t {
					const char*  m_one;
					const char*  m_other;
					std::int32_t m_slot;
				};
				constexpr run_t runs_of[]{ { "184544", "184545", 1 }, { "184545", "184544", 0 }, { "111780", "111781", 1 }, { "111781", "111780", 0 }, { "67591", "67590", 1 }, { "67590", "67591", 0 }, { "156179", "156180", 1 }, { "156180", "156179", 0 }, { "131850", "131849", 1 }, { "131849", "131850", 0 }, { "160257", "160256", 1 }, { "160256", "160257", 0 }, { "95164", "95163", 1 }, { "95163", "95164", 0 }, { "124194", "124195", 1 }, { "124195", "124194", 0 }, { "129453", "129454", 1 }, { "129454", "129453", 0 }, { "85067", "85066", 1 }, { "85066", "85067", 0 } };
				for( const run_t& one : runs_of ) {
					replay_demo_t run;
					if( !replay_of( folder, one.m_one, one.m_other, one.m_slot, run ) ) {
						std::printf( "    press together: %s not read\n", one.m_one );
						runs = false;
						continue;
					}
					press_pairs( run, pairs );
					// orange presses both levers, 2b at 1992 and 2a at 2002;
					// blue never uses anything.
					const bool orange = std::strcmp( one.m_one, "129453" ) == 0;
					bool       right  = pairs.empty( );
					if( orange )
						right = pairs.size( ) == 2 && std::strcmp( pairs[ 0 ].m_own.m_name, "lever_2b-push_button_knob" ) == 0 && std::strcmp( pairs[ 0 ].m_other.m_name, "lever_2a-push_button_knob" ) == 0 && pairs[ 0 ].m_use == 1992 && !pairs[ 0 ].m_theirs && std::strcmp( pairs[ 1 ].m_own.m_name, "lever_2a-push_button_knob" ) == 0 && pairs[ 1 ].m_use == 2002 && !pairs[ 1 ].m_theirs;
					for( const press_pair_t& pair : pairs )
						std::printf( "    press together: %s presses %s at %d (open %d to %d) with %s (open %d to %d)\n", one.m_one, pair.m_own.m_name, pair.m_use,
						             pair.m_own.m_open, pair.m_own.m_close, pair.m_other.m_name, pair.m_other.m_open, pair.m_other.m_close );
					if( !right ) {
						std::printf( "    press together: %s has %zu pairs\n", one.m_one, pairs.size( ) );
						runs = false;
					}
				}
			} else
				std::printf( "    press together: the WR runs skipped (P2SR_TEST_DEMOS has no board demos)\n" );

			const bool all = paired && line && waits && played && runs;
			if( !all )
				std::printf( "    press together: paired %d line %d waits %d played %d (%zu, %zu at %d, %zu at %d) runs %d\n", paired, line, waits, played,
				             in_step.m_presses.size( ), stuck.m_presses.size( ), stuck.m_presses.empty( ) ? -1 : stuck.m_presses[ 0 ], late.m_presses.size( ),
				             late.m_presses.empty( ) ? -1 : late.m_presses[ 0 ], runs );
			if( !all )
				std::printf( "    press together: waiting %zu at %d, watched to %d\n", waiting.m_presses.size( ), waiting.m_presses.empty( ) ? -1 : waiting.m_presses[ 0 ],
				             watched.m_last );
			return all;
		}

		bool test_portal_moved_opens( ) {
			using namespace recorded_partner;
			gate_t portal       = named( "orange portal 1", gate_kind_t::portal );
			portal.m_portal     = 1;
			portal.m_position   = { -10242.6f, -544.0f, 56.0f };
			portal.m_angles     = { 0.0f, 270.0f, 0.0f };
			const bool function = moved_to( portal, "prop_portal", "NewLocation", "-10242.600 -544.000 56.000 0.000 270.000 0.000" ) &&
			                      moved_to( portal, "prop_portal", "newlocation", "-10230 -544 60 0 270 0" ) &&
			                      !moved_to( portal, "prop_portal", "NewLocation", "-10142.6 -544.0 56.0 0 270 0" ) &&
			                      !moved_to( portal, "prop_portal", "SetActivatedState", "-10242.6 -544.0 56.0 0 270 0" ) &&
			                      !moved_to( portal, "prop_weighted_cube", "NewLocation", "-10242.6 -544.0 56.0 0 270 0" ) &&
			                      !moved_to( portal, "prop_portal", "NewLocation", "-10242.6 -544.0" ) &&
			                      !moved_to( named( "@exit_door", gate_kind_t::door ), "prop_portal", "NewLocation", "0 0 0 0 0 0" );

			hold_rig_t rig;
			rig.m_replay.wait( wait_for( 620, portal ) );
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1100 );
			rig.m_replay.gate_opened( "", "prop_portal", "NewLocation", 1100, "-10142.600 -544.000 56.000 0.000 270.000 0.000" );
			const bool elsewhere = !rig.m_replay.holds( )[ 0 ].m_open && rig.m_replay.holds( )[ 0 ].m_opened < 0;
			rig.m_replay.gate_opened( "", "prop_portal", "NewLocation", 1101, "-10242.600 -544.000 56.000 0.000 270.000 0.000" );
			rig.follow( 1101, 1110 );
			const bool opened = rig.m_replay.holds( )[ 0 ].m_open && rig.m_replay.waited( ) == 80;
			if( !( function && elsewhere && opened ) )
				std::printf( "    portal moved opens: function %d elsewhere %d opened %d (waited %d)\n", function, elsewhere, opened, rig.m_replay.waited( ) );
			return function && elsewhere && opened;
		}

		// a meeting point of the walking run over x 20 to 60 (a player is 32
		// wide: its box from 36), met by "relay" Trigger.
		recorded_partner::track_meeting_t meeting_at( std::int32_t arrive, std::int32_t meet ) {
			recorded_partner::track_meeting_t meeting{ };
			copy_text( meeting.m_name, "airlock_1" );
			copy_text( meeting.m_target, "relay" );
			copy_text( meeting.m_input, "Trigger" );
			meeting.m_kind        = meetings::kind_t::airlock;
			meeting.m_box         = { meetings::robot_t::any, { 36.0f, -50.0f, -10.0f }, { 60.0f, 50.0f, 50.0f } };
			meeting.m_runner_box  = meeting.m_box;
			meeting.m_arrive      = arrive;
			meeting.m_meet        = meet;
			meeting.m_runner_meet = -1;
			return meeting;
		}

		// a track's meeting point: arrived at the first tick of the stay in
		// its box the meeting was in, met the first tick both robots were in
		// theirs, plus its delay; without the runner there, the arrival; an
		// exit the track never reaches is stood in from its end.
		bool test_track_meetings( ) {
			using namespace recorded_partner;
			const replay_demo_t  demo = walking_run( );
			meetings::meetings_t meetings{ };
			meetings::meeting_t  airlock{ };
			airlock.m_name   = "airlock_1";
			airlock.m_kind   = meetings::kind_t::airlock;
			airlock.m_boxes  = { { meetings::robot_t::any, { 36.0f, -50.0f, -10.0f }, { 60.0f, 50.0f, 50.0f } } };
			airlock.m_target = "relay";
			airlock.m_input  = "Trigger";
			airlock.m_delay  = 0.1f;
			meetings::meeting_t exit{ };
			exit.m_name   = "exit";
			exit.m_kind   = meetings::kind_t::exit;
			exit.m_boxes  = { { meetings::robot_t::orange, { 300.0f, -10.0f, 0.0f }, { 320.0f, 10.0f, 90.0f } },
			                  { meetings::robot_t::blue, { 300.0f, 20.0f, 0.0f }, { 320.0f, 40.0f, 90.0f } } };
			exit.m_target = "blue-proxy";
			exit.m_input  = "OnProxyRelay2";
			meetings::meeting_t start{ };
			start.m_kind        = meetings::kind_t::start;
			start.m_boxes       = airlock.m_boxes;
			meetings.m_meetings = { start, airlock, exit };
			// the runner comes into the box at the run's 642.
			std::vector< demos::track_moment_t > runner;
			for( std::int32_t tick = 600; tick < 700; tick += 3 )
				runner.push_back( { tick, { tick >= 640 ? 50.0f : -200.0f, 0.0f, 0.0f }, { }, false } );

			std::vector< track_meeting_t > track;
			track_meetings( meetings, robot_t::orange, demo.m_moments, runner, 600, 699, track );
			const bool met = track.size( ) == 2 && std::strcmp( track[ 0 ].m_name, "airlock_1" ) == 0 && track[ 0 ].m_arrive == 620 && track[ 0 ].m_meet == 642 + 6 && track[ 0 ].m_runner_meet == 642 + 6 &&
			                 !track[ 0 ].m_placed && std::strcmp( track[ 1 ].m_name, "exit" ) == 0 && track[ 1 ].m_placed && track[ 1 ].m_arrive == 699 &&
			                 track[ 1 ].m_place.m_x == 300.0f && track[ 1 ].m_place.m_y == 0.0f;
			std::vector< track_meeting_t > alone;
			track_meetings( meetings, robot_t::orange, demo.m_moments, { }, 600, 699, alone );
			const bool arrival = alone.size( ) == 2 && alone[ 0 ].m_arrive == 620 && alone[ 0 ].m_meet == 620 && alone[ 0 ].m_runner_meet == -1;
			// blue's exit box is another: placed in it.
			std::vector< track_meeting_t > blue;
			track_meetings( meetings, robot_t::blue, demo.m_moments, runner, 600, 699, blue );
			const bool boxes = blue.size( ) == 2 && blue[ 1 ].m_place.m_y == 20.0f && in_box( blue[ 0 ].m_box, { 30.0f, 0.0f, 0.0f } ) &&
			                   !in_box( blue[ 0 ].m_box, { 0.0f, 0.0f, 0.0f } ) && !in_box( blue[ 0 ].m_box, { 30.0f, 0.0f, 100.0f } );
			if( !( met && arrival && boxes ) )
				std::printf( "    track meetings: met %d (%zu: %d %d) arrival %d boxes %d\n", met, track.size( ), track.empty( ) ? -1 : track[ 0 ].m_arrive,
				             track.empty( ) ? -1 : track[ 0 ].m_meet, arrival, boxes );
			return met && arrival && boxes;
		}

		// D2: a door the runner's button opens through a relay is waited for
		// until its own input; one whose button the runner didn't press, or
		// pressed after it opened, isn't.
		bool test_runner_opened( ) {
			using namespace recorded_partner;
			demos::map_io_t io{ };
			const auto      entity = [ & ]( const char* class_name, const char* name, std::vector< demos::map_io_output_t > outputs ) {
                demos::map_io_entity_t one{ };
                one.m_class_name   = class_name;
                one.m_target_name  = name;
                one.m_first_output = io.m_outputs.size( );
                one.m_output_count = outputs.size( );
                for( demos::map_io_output_t& output : outputs )
                    io.m_outputs.push_back( output );
                io.m_entities.push_back( one );
			};
			entity( "prop_button", "button_1", { { "OnPressed", "relay_open", "Trigger", "", 0.0f, -1 } } );
			entity( "logic_relay", "relay_open", { { "OnTrigger", "door_1-proxy", "OnProxyRelay1", "", 0.0f, -1 }, { "OnTrigger", "door_1", "Open", "", 0.5f, -1 } } );
			entity( "prop_testchamber_door", "door_1", { } );
			entity( "prop_floor_button", "button_2", { { "OnPressed", "fizzler_1", "Disable", "", 0.0f, -1 } } );
			entity( "trigger_portal_cleanser", "fizzler_1", { } );
			gate_t door    = named( "door_1", gate_kind_t::door );
			door.m_open    = 700;
			gate_t fizzler = named( "fizzler_1", gate_kind_t::fizzler );
			fizzler.m_open = 700;
			demos::press_change_t press{ };
			press.m_tick = 650;
			press.m_down = true;
			copy_text( press.m_name, "button_1" );
			char       target[ 96 ]{ }, input[ 48 ]{ };
			const bool opened = runner_opened( io, door, { press }, target, sizeof( target ), input, sizeof( input ) ) && std::strcmp( target, "door_1" ) == 0 &&
			                    std::strcmp( input, "Open" ) == 0;
			const bool theirs = !runner_opened( io, fizzler, { press }, target, sizeof( target ), input, sizeof( input ) );
			press.m_tick      = 750;
			const bool later  = !runner_opened( io, door, { press }, target, sizeof( target ), input, sizeof( input ) );
			if( !( opened && theirs && later ) )
				std::printf( "    runner opened: opened %d (%s %s) theirs %d later %d\n", opened, target, input, theirs, later );
			return opened && theirs && later;
		}

		// the clock: the partner stands at its arrival in a meeting point
		// until it is met, then plays on from the run's meeting there, its
		// wait not carried on; Strict doesn't wait there; a savestate puts
		// the clock and waits back.
		bool test_meeting_clock( ) {
			using namespace recorded_partner;
			replay_demo_t demo = walking_run( );
			demo.m_meetings    = { meeting_at( 620, 625 ) };
			hold_rig_t rig( demo );
			Replay&    replay  = rig.m_replay;
			const bool started = replay.start( 1000 );
			rig.follow( 1000, 1050 );
			const bool waiting = replay.player_tick( 1050 ) == 620 && replay.waited( ) == 30 && replay.waiting_at( ) && replay.waiting_at( )->m_meeting == 0 &&
			                     rig.command( 1051 ).m_forward == 0.0f;
			clock_save_t save;
			replay.save_clock( save );
			replay.gate_opened( "relay", "logic_relay", "Trigger", 1051 );
			rig.follow( 1051, 1060 );
			const bool met = replay.anchor_run( ) == 625 && replay.anchor_server( ) == 1051 && replay.player_tick( 1060 ) == 634 && rig.command( 1061 ).m_forward == 1.0f;
			replay.load_clock( save );
			rig.follow( 1050, 1052 );
			const bool kept = replay.anchor_run( ) == 600 && replay.player_tick( 1052 ) == 620 && replay.waiting_at( ) && replay.waited( ) >= 31;

			// the runner there first in the run (its 600) but last here: the
			// partner, waiting, stands the run's 20 ticks more, then plays on.
			demo.m_meetings[ 0 ].m_runner_meet = 600;
			hold_rig_t later( demo );
			later.m_replay.start( 1000 );
			later.follow( 1000, 1050 );
			later.m_replay.gate_opened( "relay", "logic_relay", "Trigger", 1051 );
			later.follow( 1051, 1070 );
			const std::int32_t standing = later.m_replay.player_tick( 1070 );
			later.follow( 1071, 1080 );
			const bool stands = standing == 620 && later.m_replay.player_tick( 1080 ) == 629 && later.m_replay.anchor_run( ) == 620;

			hold_rig_t strict_rig( demo );
			strict_rig.m_replay.set_strict( true );
			strict_rig.m_replay.start( 1000 );
			strict_rig.follow( 1000, 1050 );
			const bool strict = strict_rig.m_replay.holds( ).empty( ) && strict_rig.m_replay.player_tick( 1050 ) == 650 && strict_rig.m_replay.waited( ) == 0;
			if( !( started && waiting && met && kept && stands && strict ) )
				std::printf( "    meeting clock: started %d waiting %d (%d, %d) met %d (%d %d %d) kept %d (%d) stands %d (%d %d) strict %d\n", started, waiting,
				             replay.player_tick( 1050 ), replay.waited( ), met, replay.anchor_run( ), replay.anchor_server( ), replay.player_tick( 1060 ), kept,
				             replay.player_tick( 1052 ), stands, standing, later.m_replay.player_tick( 1080 ), strict );
			return started && waiting && met && kept && stands && strict;
		}

		// a dependency that never comes: with the runner in the next meeting
		// point for a second, the partner fades out, is put at its arrival
		// there, fades in and waits for the meeting; the runner there before
		// the partner gets there sees when it will.
		bool test_catch_up( ) {
			using namespace recorded_partner;
			replay_demo_t demo  = walking_run( );
			demo.m_meetings     = { meeting_at( 650, 655 ) };
			demo.m_dependencies = { wait_for( 610, named( "door_1", gate_kind_t::door ) ) };
			hold_rig_t     rig( demo );
			Replay&        replay = rig.m_replay;
			player_state_t runner{ };
			runner.m_known    = true;
			runner.m_position = { 45.0f, 0.0f, 0.0f };
			replay.watch( runner );
			replay.start( 1000 );
			std::int32_t ticks{ };
			// the door holds it at 610 until the catch up puts it there (#1429).
			const bool early = replay.arriving( 1000, ticks ) == 0 && ticks == 10 + catch_up_ticks + catch_up_fade_ticks;
			rig.follow( 1000, 1069 );
			const bool waiting = replay.player_tick( 1069 ) == 610 && rig.m_fades.empty( );
			// 60 ticks after it began to wait with the runner there (our
			// 1010): it fades out, and the fade's ticks later is moved.
			rig.follow( 1070, 1070 );
			const bool fading = rig.m_fades.size( ) == 1 && !rig.m_fades[ 0 ];
			follow_t   did    = follow_t::none;
			for( std::int32_t tick = 1071; tick <= 1070 + catch_up_fade_ticks; ++tick ) {
				player_state_t partner{ };
				partner.m_known    = true;
				partner.m_position = { 10.0f, 0.0f, 0.0f };
				did                = replay.follow( tick, partner, false );
			}
			const bool caught = did == follow_t::caught_up && rig.m_moved && rig.m_moved_to.m_x == 50.0f && rig.m_fades.size( ) == 2 && rig.m_fades[ 1 ] &&
			                    replay.holds( )[ 0 ].m_open && replay.anchor_run( ) == 650;
			rig.follow( 1090, 1100 );
			const bool meets = replay.player_tick( 1100 ) == 650 && replay.waiting_at( ) && replay.waiting_at( )->m_meeting == 0;
			if( !( early && waiting && fading && caught && meets ) )
				std::printf( "    catch up: early %d (%d) waiting %d (%d) fading %d caught %d (%d %.0f %zu) meets %d (%d)\n", early, ticks, waiting, replay.player_tick( 1069 ),
				             fading, caught, static_cast< int >( did ), static_cast< double >( rig.m_moved_to.m_x ), rig.m_fades.size( ), meets, replay.player_tick( 1100 ) );
			return early && waiting && fading && caught && meets;
		}

		// D3: the runner's half of a both-press lasts its window: heard long
		// before the partner gets there, it waits for another; one let go of
		// isn't one.
		bool test_press_window( ) {
			using namespace recorded_partner;
			replay_demo_t demo  = walking_run( );
			dependency_t  press = wait_for( 620, named( "counter", gate_kind_t::mover ) );
			press.m_kind        = dependency_kind_t::press;
			press.m_window      = 0.25f;
			copy_text( press.m_target, "counter" );
			demo.m_dependencies = { press };
			hold_rig_t rig( demo );
			Replay&    replay = rig.m_replay;
			replay.start( 1000 );
			replay.gate_opened( "counter", "math_counter", "Add", 1001 );
			rig.follow( 1000, 1040 );
			const bool waiting = replay.player_tick( 1040 ) == 620;
			replay.gate_opened( "counter", "math_counter", "Subtract", 1041 );
			rig.follow( 1041, 1045 );
			const bool released = replay.player_tick( 1045 ) == 620;
			replay.gate_opened( "counter", "math_counter", "Add", 1046 );
			rig.follow( 1046, 1050 );
			const bool goes = replay.player_tick( 1050 ) > 620;
			if( !( waiting && released && goes ) )
				std::printf( "    press window: waiting %d released %d goes %d (%d)\n", waiting, released, goes, replay.player_tick( 1050 ) );
			return waiting && released && goes;
		}

		// #1464: a player's portal does the run's portal's job when it is on
		// its surface and over it, wherever the player's aim put it there.
		bool test_portal_serves( ) {
			using namespace recorded_partner;
			// Flings: the wall the partner walks into (blue portal 2, facing
			// +x), and a player's shot 60 units along it (#1464's report).
			gate_t wall     = named( "blue portal 2", gate_kind_t::portal );
			wall.m_portal   = 2;
			wall.m_position = { -64.0f, -155.1f, 184.0f };
			portal_placed_event_t placed{ };
			placed.m_portal   = 1;
			placed.m_position = { -64.0f, -95.0f, 184.0f };
			const bool along  = opens( wall, placed, 1 );
			const bool beside = !serves( wall, { -64.0f, -219.2f, 184.0f } ) && !serves( wall, { -20.0f, -155.1f, 184.0f } );
			const bool above  = serves( wall, { -64.0f, -155.1f, 290.0f } ) && !serves( wall, { -64.0f, -155.1f, 296.1f } );
			// Lasers: blue's first portal 2 (603), 108 units along the wall
			// from the one the partner goes through (777), isn't it (#965).
			gate_t lasers     = wall;
			lasers.m_position = { -921.0f, -256.0f, -520.0f };
			lasers.m_angles   = { 0.0f, 90.0f, 0.0f };
			const bool first  = !serves( lasers, { -1029.0f, -256.0f, -520.0f } ) && serves( lasers, { -960.0f, -256.0f, -520.0f } );
			// a floor portal (Flings' orange portal 1): on the floor over it,
			// not on the wall beside it.
			gate_t floor     = wall;
			floor.m_position = { 704.0f, 1056.0f, 18.0f };
			floor.m_angles   = { 270.0f, 97.9f, 0.0f };
			const bool flat  = serves( floor, { 650.0f, 1100.0f, 18.5f } ) && !serves( floor, { 704.0f, 1056.0f, 74.0f } );
			if( !( along && beside && above && first && flat ) )
				std::printf( "    portal serves: along %d beside %d above %d first %d flat %d\n", along, beside, above, first, flat );
			return along && beside && above && first && flat;
		}

		// every board run pair in P2SR_TEST_DEMOS (#1464): each D1 wait's own
		// portal serves it, and a portal of the pair the runner moved away from
		// before it (placed elsewhere first) doesn't open it early.
		bool test_board_portal_waits( ) {
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::error_code   error;
			if( folder.empty( ) || !std::filesystem::is_directory( folder, error ) ) {
				std::printf( "    board portal waits: skipped (no P2SR_TEST_DEMOS)\n" );
				return true;
			}
			std::vector< std::string > ids;
			for( const auto& file : std::filesystem::directory_iterator( folder, error ) ) {
				const std::string name = file.path( ).stem( ).string( );
				if( name.rfind( "board_", 0 ) == 0 && file.path( ).extension( ) == ".dem" )
					ids.push_back( name.substr( 6 ) );
			}
			bool ok = true;
			int  waits{ };
			for( const std::string& id : ids ) {
				for( const std::string& other : ids ) {
					std::string bytes, other_bytes;
					if( id == other || !read_board_demo( folder, id.c_str( ), bytes ) || !read_board_demo( folder, other.c_str( ), other_bytes ) )
						continue;
					const auto*                     data       = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
					const auto*                     other_data = reinterpret_cast< const std::uint8_t* >( other_bytes.data( ) );
					const robot_t                   robot      = demos::recorded_robot( data, bytes.size( ) );
					const robot_t                   runner     = demos::recorded_robot( other_data, other_bytes.size( ) );
					recorded_partner::replay_demo_t demo, theirs;
					if( robot == runner || !recorded_partner::read_replay( data, bytes.size( ), robot == robot_t::orange ? 1 : 0, 0, demo ) ||
					    !recorded_partner::read_replay( other_data, other_bytes.size( ), runner == robot_t::orange ? 1 : 0, 0, theirs ) ||
					    std::strcmp( demo.m_map, theirs.m_map ) != 0 )
						continue;
					recorded_partner::share_timer( other_data, other_bytes.size( ), demo );
					if( !recorded_partner::share_gates( other_data, other_bytes.size( ), demo ) )
						continue;
					recorded_partner::build_track( demo, nullptr, nullptr, nullptr );
					for( const recorded_partner::dependency_t& wait : demo.m_dependencies ) {
						if( wait.m_kind != recorded_partner::dependency_kind_t::portal )
							continue;
						++waits;
						const gate_t& gate = wait.m_gate;
						bool          good = recorded_partner::serves( gate, gate.m_position );
						for( const gate_t& before : demo.m_gates ) {
							if( before.m_kind == gate_kind_t::portal && before.m_owner == gate.m_owner && before.m_portal == gate.m_portal && before.m_close == gate.m_open &&
							    recorded_partner::apart( before.m_position, gate.m_position ) > recorded_partner::portal_width && recorded_partner::serves( gate, before.m_position ) )
								good = false;
						}
						if( !good )
							std::printf( "    board portal waits: %s (%s) %s at run tick %d\n", demo.m_map, id.c_str( ), gate.m_name, wait.m_tick );
						ok = ok && good;
					}
				}
			}
			std::printf( "    board portal waits: %d portal waits over %zu board demos\n", waits, ids.size( ) );
			return ok;
		}

		constexpr test_t tests[]{
		    { "partner clock track meetings", test_track_meetings },
		    { "partner clock runner opened", test_runner_opened },
		    { "partner clock meetings", test_meeting_clock },
		    { "partner clock catch up", test_catch_up },
		    { "partner clock press window", test_press_window },
		    { "partner gates door changes", test_door_changes },
		    { "partner gates fizzlers and movers", test_fizzler_and_mover },
		    { "partner gates portals", test_portals },
		    { "partner gates merge and doors", test_merge_and_doors },
		    { "partner gates built demo", test_built_demo },
		    { "partner gates world record demos", test_world_record_demos },
		    { "partner gates hold tick", test_hold_tick },
		    { "partner gates replay holds", test_replay_holds },
		    { "partner gates two gates and idle", test_two_gates_and_idle },
		    { "partner gates through a portal", test_through_portal },
		    { "partner gates wait clear of the player", test_wait_clear_of_player },
		    { "partner gates outcome commands", test_outcome_commands },
		    { "partner gates world record outcomes", test_world_record_outcomes },
		    { "partner gates use through portals", test_use_through_portals },
		    { "partner gates fling crushers outcomes", test_fling_crushers_outcomes },
		    { "partner gates portal fallback", test_portal_fallback },
		    { "partner gates bridge testing ball", test_bridge_testing_ball },
		    { "partner gates portal moved opens", test_portal_moved_opens },
		    { "partner gates portal serves", test_portal_serves },
		    { "partner gates board portal waits", test_board_portal_waits },
		    { "partner gates shot waits", test_shot_waits },
		    { "partner gates ball flight", test_ball_flight },
		    { "partner gates press together", test_press_together },
		    { "partner gates pickup comes later", test_pickup_comes_later },
		};
	}

	// partner clock and gate tests go here, in this file only.
	test_table_t partner_clock_tests( ) noexcept {
		return make_table( tests );
	}
}
