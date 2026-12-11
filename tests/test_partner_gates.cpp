#include "demos/demo_entities.h"
#include "demos/demo_gates.h"
#include "recorded_partner/map_gates.h"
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
#include <string>
#include <vector>

// the run's gates read from its demos (#962, docs/recorded_partner_adaptive.md).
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
			// portals (at 790 and 1218), not its first; before its shots at
			// 651, 1165 and 1288 it waits for blue's portal 2 (603), portal 1
			// (1141) and blue taking turret 2 (1253).
			std::vector< recorded_partner::run_hold_t > holds;
			recorded_partner::run_holds( lasers, holds );
			const auto has = [ & ]( const char* name, std::int32_t open, bool step ) {
				return std::any_of( holds.begin( ), holds.end( ), [ & ]( const recorded_partner::run_hold_t& one ) {
					return std::strcmp( one.m_gate.m_name, name ) == 0 && near_tick( one.m_gate.m_open, open ) && one.m_step == step;
				} );
			};
			const auto portal_holds   = std::count_if( holds.begin( ), holds.end( ), []( const recorded_partner::run_hold_t& one ) {
                return one.m_gate.m_kind == gate_kind_t::portal && !one.m_step;
            } );
			const bool lasers_portals = portal_holds == 4 && has( "blue portal 1", 750, false ) && has( "blue portal 2", 777, false ) && has( "blue portal 2", 1175, false ) &&
			                            has( "blue portal 1", 1141, false ) && !has( "blue portal 1", 554, false ) && !has( "blue portal 2", 603, false ) &&
			                            has( "blue portal 2", 603, true ) && has( "blue portal 1", 1141, true ) && has( "turret_2", 1253, true ) && holds.size( ) == 11;
			if( !lasers_portals ) {
				for( const recorded_partner::run_hold_t& one : holds )
					std::printf( "      hold %d %s %s open %d after %d%s\n", one.m_tick, demos::gate_kind_name( one.m_gate.m_kind ), one.m_gate.m_name, one.m_gate.m_open,
					             one.m_after, one.m_step ? " (step)" : "" );
			}
			if( !lasers_holds )
				std::printf( "    lasers holds: %d %d %d %d\n", hold( door1 ), hold( door2 ), hold( stairs ), hold( exit ) );
			return lasers_ok && lasers_holds && lasers_portals && crusher_ok;
		}

		// #963: where the partner waits for a gate: the last tick before its
		// path comes within gate_reach after the gate opened, never before
		// hold_after_open ticks after it; not at all when the path doesn't
		// go there or the gate's place isn't known.
		// a gate by name and kind, for a hold.
		gate_t named( const char* name, gate_kind_t kind ) {
			gate_t gate{ };
			copy_text( gate.m_name, name );
			gate.m_kind  = kind;
			gate.m_close = -1;
			return gate;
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
			// already within reach when it opens: 2 ticks after.
			const bool waiting = hold_tick( door, moments ) == 52;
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
			// the pair, near the run's; the partner's own doesn't; nor does a
			// portal a pickup or another kind.
			gate_t portal     = door;
			portal.m_kind     = gate_kind_t::portal;
			portal.m_portal   = 2;
			portal.m_position = { 100.0f, 0.0f, 0.0f };
			portal_placed_event_t placed{ };
			placed.m_player      = 0;
			placed.m_portal      = 1;
			placed.m_position    = { 130.0f, 20.0f, 0.0f };
			const bool player    = opens( portal, placed, 1 );
			placed.m_portal      = 0;
			const bool other_one = opens( portal, placed, 1 );
			placed.m_portal      = 1;
			placed.m_player      = 1;
			const bool own       = opens( portal, placed, 1 );
			placed.m_player      = 0;
			placed.m_position    = { 171.0f, 0.0f, 0.0f };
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
			bool                       m_moved{ };  // the last teleport moved it
			vector_t                   m_moved_to{ };
			vector_t                   m_velocity{ };  // the last teleport's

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
				sources.m_run = []( void* context, const char* command ) {
					static_cast< hold_rig_t* >( context )->m_signals.emplace_back( command );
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
					m_replay.follow( tick, player, 16, true );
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
			replay.hold( 620, named( "@exit_door", gate_kind_t::door ) );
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

			// the run got to its hold 10 ticks after the door opened: a door
			// opened 8 ticks before the run gets there is waited for 2 more,
			// so the run's next tick is 11 after it opened, as in the run.
			hold_rig_t later;
			later.m_replay.hold( 620, named( "@exit_door", gate_kind_t::door ), 10 );
			later.m_replay.start( 1000 );
			later.follow( 1000, 1011 );
			later.m_replay.gate_opened( "@exit_door", "prop_testchamber_door", "Open", 1012 );
			later.follow( 1012, 1023 );
			const bool after = later.m_replay.waited( ) == 2 && later.m_replay.player_tick( 1023 ) == 621 && later.m_replay.holds( )[ 0 ].m_open;
			if( !( started && waiting && opened && timed && again && open_before && after ) )
				std::printf( "    replay holds: started %d waiting %d (%d, %.0f %.0f %u) opened %d (%.0f %.0f, %zu signals) timed %d (%d) again %d open before %d (%d) after %d (%d)\n",
				             started, waiting, replay.waited( ), static_cast< double >( still.m_forward ), static_cast< double >( still.m_angles.m_y ), still.m_buttons, opened,
				             static_cast< double >( going.m_forward ), static_cast< double >( going.m_angles.m_y ), rig.m_signals.size( ), timed, replay.waited( ), again,
				             open_before, replay.player_tick( 2030 ), after, later.m_replay.waited( ) );
			return started && waiting && opened && timed && again && open_before && after;
		}

		// #964: two gates at one hold: it goes on once both are open. waiting,
		// it turns toward the other player near it, a little each tick, and
		// eases back to the run's view once it goes on.
		bool test_two_gates_and_idle( ) {
			using namespace recorded_partner;
			hold_rig_t rig;
			Replay&    replay = rig.m_replay;
			replay.hold( 620, named( "airlock_1-door1", gate_kind_t::door ) );
			replay.hold( 620, named( "fizzler", gate_kind_t::fizzler ) );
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

		// #965: where the run went through a portal, a player already through
		// it (the run's packets come every few ticks) isn't pulled back to its
		// entry; one that missed it is, to its exit.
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
                return replay.follow( tick, player, 16, false );
			};
			bool walked = true;
			for( std::int32_t tick = 1000; tick < 1050; ++tick )
				walked = walked && follow( tick, static_cast< float >( tick - 1000 ) ) == follow_t::none;
			// the run's 650 is still the entry; the player is out already.
			const bool through = follow( 1050, 1001.0f ) == follow_t::none && replay.pull_backs( ) == 0;
			// a tick or two behind the run out of it, the player is still to
			// go through (#1009); the entry is the run's moment before.
			vector_t   near_side{ };
			const bool crossed = just_crossed( demo.m_moments, 651, near_side ) && near_side.m_x == 50.0f && just_crossed( demo.m_moments, 651 + crossing_late, near_side ) &&
			                     !just_crossed( demo.m_moments, 650, near_side ) && !just_crossed( demo.m_moments, 652 + crossing_late, near_side ) &&
			                     !just_crossed( walking_run( ).m_moments, 651, near_side );
			const bool behind = follow( 1051, 50.0f ) == follow_t::none && follow( 1052, 51.0f ) == follow_t::none && replay.pull_backs( ) == 0;
			// stuck at the entry once the run is well out: back to the exit.
			const bool missed = follow( 1052 + crossing_late, 51.0f ) == follow_t::pulled_back && replay.pull_backs( ) == 1 && replay.pulled_by( ) > 900.0f;
			if( !( started && walked && through && crossed && behind && missed ) )
				std::printf( "    through a portal: started %d walked %d through %d crossed %d behind %d missed %d (%u, %.0f)\n", started, walked, through, crossed, behind,
				             missed, replay.pull_backs( ), static_cast< double >( replay.pulled_by( ) ) );
			return started && walked && through && crossed && behind && missed;
		}

		// #965: waiting, the partner never stands in the other player: with
		// them in its spot it waits back along its run where it is clear of
		// them (put there at once if it is in them), and once they are well
		// away it walks to its spot again, no faster than clear_speed and
		// never pulled back. not back through a portal, nor to a spot in the air.
		bool test_wait_clear_of_player( ) {
			using namespace recorded_partner;
			const replay_demo_t walk = walking_run( );
			vector_t            spot{ };
			const bool          found = clear_spot( walk.m_moments, 640, { 40.0f, 10.0f, 0.0f }, spot ) && spot.m_x == 1.0f;
			const bool          clear = clear_spot( walk.m_moments, 640, { 200.0f, 0.0f, 0.0f }, spot ) && spot.m_x == 40.0f;
			// in the air above its path, or on a floor below it.
			const bool    above  = clear_spot( walk.m_moments, 640, { 60.0f, 10.0f, 30.0f }, spot ) && spot.m_x == 21.0f;
			const bool    below  = clear_spot( walk.m_moments, 640, { 40.0f, 0.0f, -80.0f }, spot ) && spot.m_x == 40.0f;
			replay_demo_t portal = walk;
			for( demos::demo_moment_t& moment : portal.m_moments ) {
				if( moment.m_tick > 620 )
					moment.m_position.m_x += 950.0f;
			}
			const bool    no_portal = !clear_spot( portal.m_moments, 640, { 990.0f, 10.0f, 0.0f }, spot );
			replay_demo_t jumping   = walk;
			for( demos::demo_moment_t& moment : jumping.m_moments ) {
				if( moment.m_tick <= 610 )
					moment.m_velocity.m_z = 50.0f;
			}
			const bool no_air = !clear_spot( jumping.m_moments, 640, { 40.0f, 10.0f, 0.0f }, spot );

			hold_rig_t rig;
			Replay&    replay = rig.m_replay;
			replay.hold( 640, named( "@exit_door", gate_kind_t::door ) );
			const bool started = replay.start( 1000 ) && rig.m_source;
			rig.follow( 1000, 1045 );
			const auto at = [ & ]( std::int32_t tick, float x ) {
				player_state_t partner{ };
				partner.m_known    = true;
				partner.m_position = { x, 0.0f, 0.0f };
				return replay.follow( tick, partner, 16, true );
			};
			player_state_t other{ };
			other.m_known    = true;
			other.m_position = { 40.0f, 10.0f, 0.0f };
			replay.watch( other );
			// in them already: put clear at once, not a pull-back.
			const bool back  = at( 1046, 40.0f ) == follow_t::none && rig.m_moved && rig.m_moved_to.m_x == 1.0f && rig.m_velocity.m_x == 0.0f && replay.pull_backs( ) == 0;
			const bool stays = at( 1047, 1.0f ) == follow_t::none && std::fabs( rig.m_velocity.m_x ) < 0.01f;
			// a little away, still near: it stays clear.
			other.m_position = { 70.0f, 10.0f, 0.0f };
			replay.watch( other );
			const bool near  = at( 1048, 1.0f ) == follow_t::none && std::fabs( rig.m_velocity.m_x ) < 0.01f;
			other.m_position = { 200.0f, 0.0f, 0.0f };
			replay.watch( other );
			const bool again = at( 1049, 1.0f ) == follow_t::none && !rig.m_moved && std::fabs( rig.m_velocity.m_x - clear_speed ) < 0.01f && replay.pull_backs( ) == 0;
			if( !( found && clear && above && below && no_portal && no_air && started && back && stays && near && again ) )
				std::printf( "    wait clear: found %d (%.0f) clear %d above %d below %d portal %d air %d started %d back %d (%.0f, %u) stays %d near %d again %d\n", found,
				             static_cast< double >( spot.m_x ), clear, above, below, no_portal, no_air, started, back, static_cast< double >( rig.m_velocity.m_x ), replay.pull_backs( ),
				             stays, near, again );
			return found && clear && above && below && no_portal && no_air && started && back && stays && near && again;
		}

		// a run 800 ticks long from the server's 600: 4 units a tick along x,
		// on the ground, its view's yaw the ticks into the run.
		recorded_partner::replay_demo_t long_run( ) {
			recorded_partner::replay_demo_t demo{ };
			for( std::int32_t tick = 600; tick < 1400; ++tick ) {
				const float      into = static_cast< float >( tick - 600 );
				demos::usercmd_t command{ };
				command.m_angles  = { 0.0f, into, 0.0f };
				command.m_forward = 1.0f;
				demo.m_commands.push_back( { tick, 0, command } );
				demo.m_moments.push_back( { tick, { 4.0f * into, 0.0f, 0.0f }, { 240.0f, 0.0f, 0.0f }, command.m_angles, 0, 0, tick } );
			}
			demo.m_run_start = 600;
			demo.m_lag       = 0;
			return demo;
		}

		demos::gate_t door_at( const char* name, float x ) {
			demos::gate_t gate = named( name, gate_kind_t::door );
			gate.m_position    = { x, 0.0f, 0.0f };
			return gate;
		}

		// #967: where a skip ahead goes. the hold the player waits at, only
		// past open gates; it lands on the ground, short of the partner's own
		// shots and uses and of a gate no hold waits for, and not for less
		// than skip_least.
		bool test_skip_landing( ) {
			using namespace recorded_partner;
			const replay_demo_t run = long_run( );
			// door A at the run's 700 (x 400), the exit door at 1300 (x 2800).
			std::vector< replay_hold_t > holds( 2 );
			holds[ 0 ].m_tick   = 700;
			holds[ 0 ].m_ticks  = -1;
			holds[ 0 ].m_gate   = door_at( "door_a", 420.0f );
			holds[ 0 ].m_opened = -1;
			holds[ 1 ].m_tick   = 1300;
			holds[ 1 ].m_ticks  = -1;
			holds[ 1 ].m_gate   = door_at( "@exit_door", 2820.0f );
			holds[ 1 ].m_opened = -1;
			const vector_t at_exit{ 2900.0f, 0.0f, 0.0f };
			const bool     closed = skip_hold( holds, run.m_moments, 650, at_exit ) == nullptr;
			holds[ 0 ].m_opened   = 1000;
			const bool open       = skip_hold( holds, run.m_moments, 650, at_exit ) == &holds[ 1 ];
			// near the partner's spot there, not the door's middle; nowhere near.
			const bool spot    = skip_hold( holds, run.m_moments, 650, { 2600.0f, 0.0f, 0.0f } ) == &holds[ 1 ];
			const bool nowhere = skip_hold( holds, run.m_moments, 650, { 2000.0f, 0.0f, 0.0f } ) == nullptr;
			// at door A, still ahead; past it, the exit door.
			const bool first = skip_hold( holds, run.m_moments, 650, { 420.0f, 0.0f, 0.0f } ) == &holds[ 0 ] &&
			                   skip_hold( holds, run.m_moments, 700, at_exit ) == &holds[ 1 ];
			// a hold by ticks (the test's slow drive) is no gate to wait at, and closed.
			std::vector< replay_hold_t > timed = holds;
			timed[ 0 ].m_ticks                 = 30;
			const bool by_ticks                = skip_hold( timed, run.m_moments, 650, at_exit ) == nullptr;

			const bool    straight                         = skip_landing( run, holds, 831, 1300 ) == 1300;
			replay_demo_t pressing                         = run;
			pressing.m_commands[ 400 ].m_command.m_buttons = button_use;  // the run's 1000
			const bool    use                              = skip_landing( pressing, holds, 831, 1300 ) == 1000 - skip_lead;
			replay_demo_t opening                          = run;
			opening.m_gates.push_back( door_at( "@other_door", 3000.0f ) );
			opening.m_gates.back( ).m_open = 1100;
			opening.m_gates.push_back( door_at( "@exit_door", 2820.0f ) );
			opening.m_gates.back( ).m_open = 1050;
			const bool    gate             = skip_landing( opening, holds, 831, 1300 ) == 1100 - skip_lead;
			replay_demo_t hopping          = run;
			for( demos::demo_moment_t& moment : hopping.m_moments ) {
				if( moment.m_tick >= 1250 )
					moment.m_velocity.m_z = 50.0f;
			}
			const bool ground    = skip_landing( hopping, holds, 831, 1300 ) == 1249;
			const bool too_short = skip_landing( run, holds, 1250, 1300 ) == -1 && skip_landing( pressing, holds, 950, 1300 ) == -1;
			if( !( closed && open && spot && nowhere && first && by_ticks && straight && use && gate && ground && too_short ) )
				std::printf( "    skip landing: closed %d open %d spot %d nowhere %d first %d by ticks %d straight %d (%d) use %d (%d) gate %d (%d) ground %d (%d) short %d\n", closed, open,
				             spot, nowhere, first, by_ticks, straight, skip_landing( run, holds, 831, 1300 ), use, skip_landing( pressing, holds, 831, 1300 ), gate,
				             skip_landing( opening, holds, 831, 1300 ), ground, skip_landing( hopping, holds, 831, 1300 ), too_short );
			return closed && open && spot && nowhere && first && by_ticks && straight && use && gate && ground && too_short;
		}

		// #967: Skip ahead to me in a replay. off, nothing changes; on, the
		// other player waiting at the exit door while door A before it is
		// closed changes nothing either: the partner waits at door A, never
		// past it. their wait counts meanwhile, so once door A opens the
		// partner is put at its spot before the exit door, still, and waits
		// there: not a pull-back, and the time waited stays what it was.
		bool test_skip_ahead( ) {
			using namespace recorded_partner;
			// the skips, the last one's server tick, and where it put the partner and how fast.
			struct skips_t {
				std::int32_t m_count{ };
				std::int32_t m_at{ -1 };
				bool         m_moved{ };
				vector_t     m_to{ };
				vector_t     m_velocity{ };
			};
			const auto run_skip = [ & ]( bool skip, skips_t& skips, hold_rig_t& rig ) {
				Replay& replay = rig.m_replay;
				replay.hold( 700, door_at( "door_a", 420.0f ) );
				replay.hold( 1300, door_at( "@exit_door", 2820.0f ) );
				replay.set_skip( skip );
				player_state_t other{ };
				other.m_known    = true;
				other.m_position = { 2900.0f, 0.0f, 0.0f };
				replay.watch( other );
				replay.start( 1000 );
				for( std::int32_t tick = 1000; tick <= 1600; ++tick ) {
					if( tick == 1300 )
						replay.gate_opened( "door_a", "prop_testchamber_door", "Open", tick );
					player_state_t partner{ };
					partner.m_known    = true;
					partner.m_position = { 4.0f * static_cast< float >( replay.player_tick( tick ) - 600 ), 0.0f, 0.0f };
					if( replay.follow( tick, partner, 16, true ) == follow_t::skipped )
						skips = { skips.m_count + 1, tick, rig.m_moved, rig.m_moved_to, rig.m_velocity };
				}
			};
			hold_rig_t off_rig( long_run( ) );
			skips_t    off_skips;
			run_skip( false, off_skips, off_rig );
			// door A at our 1100 to 1300; then on, the run's 900 at our 1500.
			const bool off = off_skips.m_count == 0 && off_rig.m_replay.skipped( ) == 0 && off_rig.m_replay.waited( ) == 200 && off_rig.m_replay.player_tick( 1600 ) == 1000;

			hold_rig_t on_rig( long_run( ) );
			skips_t    skips;
			run_skip( true, skips, on_rig );
			const std::int32_t at     = skips.m_at;
			const Replay&      replay = on_rig.m_replay;
			// the partner waits at door A from our 1100, the run's 700, and the
			// player at the exit door all along; door A opens at our 1300, and
			// at 1301, the run's 701, it skips to 1300.
			const bool skipped = skips.m_count == 1 && at == 1301 && replay.skipped( ) == 1300 - 701 && skips.m_moved && skips.m_to.m_x == 2800.0f &&
			                     skips.m_velocity.m_x == 0.0f && replay.pull_backs( ) == 0;
			const bool waits = replay.holds( )[ 0 ].m_open && replay.holds( )[ 1 ].m_waiting && replay.player_tick( 1600 ) == 1300 && replay.waited( ) == 200 + 1600 - at;
			if( !( off && skipped && waits ) )
				std::printf( "    skip ahead: off %d (%d, %d, %d) skipped %d (%d at %d, %d, %.0f %.0f, %u) waits %d (%d, %d)\n", off, off_skips.m_count, off_rig.m_replay.waited( ),
				             off_rig.m_replay.player_tick( 1600 ), skipped, skips.m_count, at, replay.skipped( ), static_cast< double >( skips.m_to.m_x ),
				             static_cast< double >( skips.m_velocity.m_x ), replay.pull_backs( ),
				             waits, replay.player_tick( 1600 ), replay.waited( ) );
			return off && skipped && waits;
		}

		// #966: a map's gate list: labels, skips and gates of its own; a
		// gate of its own needs a kind and a position.
		bool test_map_gates( ) {
			using namespace recorded_partner;
			std::vector< map_gate_t > list;
			std::string               error;
			const bool                read = read_map_gates( R"({ "version": 1, "map": "x", "gates": [
				{ "name": "move_stairs1", "label": "the stairs" },
				{ "name": "skipped", "skip": true },
				{ "name": "door_far", "kind": "door", "position": [ 60, 0, 0 ] } ] })",
			                                                 list, error ) &&
			                  list.size( ) == 3 && list[ 0 ].m_label == "the stairs" && !list[ 0 ].m_add && list[ 1 ].m_skip && list[ 2 ].m_add &&
			                  list[ 2 ].m_kind == gate_kind_t::door && list[ 2 ].m_position.m_x == 60.0f;
			std::vector< map_gate_t > bad;
			const bool                refused = !read_map_gates( R"({ "version": 2, "gates": [ ] })", bad, error ) &&
			                     !read_map_gates( R"({ "version": 1, "gates": [ { "name": "a", "kind": "door" } ] })", bad, error ) &&
			                     !read_map_gates( R"({ "version": 1, "gates": [ { "name": "a", "kind": "window", "position": [ 1, 2, 3 ] } ] })", bad, error ) &&
			                     !read_map_gates( R"({ "version": 1, "gates": [ { "label": "no name" } ] })", bad, error ) && !read_map_gates( "[", bad, error );

			// the walk goes x 0 to 99 from the run's 600: the skipped gate's
			// hold goes, the added door is waited for before the path comes
			// within gate_reach, from the run's start on.
			const replay_demo_t       walk = walking_run( );
			std::vector< run_hold_t > holds{ { 650, named( "skipped", gate_kind_t::door ), 0, false }, { 640, named( "move_stairs1", gate_kind_t::mover ), 2, false } };
			apply_map_gates( list, walk, holds );
			const bool applied = holds.size( ) == 2 && holds[ 0 ].m_tick == 602 && std::strcmp( holds[ 0 ].m_gate.m_name, "door_far" ) == 0 &&
			                     holds[ 0 ].m_gate.m_open == 600 && holds[ 1 ].m_tick == 640;

			char       text[ 128 ];
			const auto cue = [ & ]( const char* name, gate_kind_t kind, const char* expected ) {
				wait_cue( named( name, kind ), list, text, sizeof( text ) );
				return std::strcmp( text, expected ) == 0;
			};
			const bool cues = cue( "move_stairs1", gate_kind_t::mover, "Partner waiting for the stairs" ) && cue( "@exit_door", gate_kind_t::door, "Partner waiting for the exit door" ) &&
			                  cue( "airlock_1-door2", gate_kind_t::door, "Partner waiting for airlock door 2" ) &&
			                  cue( "airlock_1-door2-x", gate_kind_t::door, "Partner waiting for a door" ) &&
			                  cue( "blue portal 1", gate_kind_t::portal, "Partner waiting for your portal" ) &&
			                  cue( "turret_2", gate_kind_t::pickup, "Partner waiting for you to pick up something" ) &&
			                  cue( "fizzler_1", gate_kind_t::fizzler, "Partner waiting for a fizzler" );
			if( !( read && refused && applied && cues ) )
				std::printf( "    map gates: read %d (%s) refused %d applied %d (%zu) cues %d (%s)\n", read, error.c_str( ), refused, applied, holds.size( ), cues, text );
			return read && refused && applied && cues;
		}

		// #1000: a hold whose gate never opens in our game lets go
		// hold_give_up ticks past the run's own lead there, and the run goes
		// on; one that opens in time doesn't.
		bool test_hold_gives_up( ) {
			using namespace recorded_partner;
			hold_rig_t rig;
			Replay&    replay = rig.m_replay;
			replay.hold( 620, named( "@exit_door", gate_kind_t::door ), 10 );
			const bool started = replay.start( 1000 );
			// our 1020 is the run's 620: it waits there, 10 + hold_give_up ticks.
			const std::int32_t last = 1020 + 10 + hold_give_up;
			rig.follow( 1000, last );
			const bool waiting = !replay.holds( )[ 0 ].m_open && replay.holds( )[ 0 ].m_waiting && replay.player_tick( last ) == 620;
			rig.follow( last + 1, last + 5 );
			const bool gave_up = replay.holds( )[ 0 ].m_open && replay.waited( ) == 10 + hold_give_up + 1 && replay.player_tick( last + 5 ) == 624;

			hold_rig_t opened;
			opened.m_replay.hold( 620, named( "@exit_door", gate_kind_t::door ), 10 );
			opened.m_replay.start( 1000 );
			opened.follow( 1000, 1100 );
			opened.m_replay.gate_opened( "@exit_door", "prop_testchamber_door", "Open", 1100 );
			opened.follow( 1101, 1120 );
			const bool in_time = opened.m_replay.holds( )[ 0 ].m_open && opened.m_replay.waited( ) == 90;
			if( !( started && waiting && gave_up && in_time ) )
				std::printf( "    hold gives up: started %d waiting %d gave up %d (%d, %d) in time %d (%d)\n", started, waiting, gave_up, replay.waited( ),
				             replay.player_tick( last + 5 ), in_time, opened.m_replay.waited( ) );
			return started && waiting && gave_up && in_time;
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

			// #1026: its use at 963 is at blue's wall portal, which the run's
			// packets have it come out of at 960 (in at 958): from there the
			// sync follows the path through it; not once crossing_late is
			// past, nor for a player away from the portal.
			const vector_t mouth{ 3645.6f, -497.0f, -217.6f };
			vector_t       near_side{ };
			const bool     through = sync_through( demo.m_moments, 962, mouth, near_side ) && !drifted( near_side, mouth, 3 ) &&
			                     !sync_through( demo.m_moments, 963 + crossing_late, mouth, near_side ) &&
			                     !sync_through( demo.m_moments, 962, { 3339.0f, 1938.9f, -96.1f }, near_side ) && !sync_through( demo.m_moments, 950, mouth, near_side );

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
				replay.follow( tick, partner, 0, false );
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
			                    presses[ 3 ]->m_delivered == server( 691 + outcome_late ) && replay.outcomes_landed( ) == 1 && through;
			if( !played )
				std::printf( "    fling crushers outcomes: through %d, armed %d, first landed %d, %zu done, delivered %d %d (%u landed %u delivered %u missed)\n", through,
				             armed, presses[ 0 ]->m_landed, done.size( ), presses[ 1 ]->m_delivered, presses[ 2 ]->m_delivered, replay.outcomes_landed( ),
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

			// a shot's sync across a portal: the player already through it is
			// left there (Doors' orange at 542: put back into the floor
			// portal it had come out of, its shot hit nothing).
			path_t crossing{ };
			crossing.m_position = { -9792.9f, -981.0f, -35.0f };
			crossing.m_through  = { -9778.7f, -671.0f, 359.8f };
			crossing.m_portal   = true;
			path_t straight     = crossing;
			straight.m_portal   = false;
			const bool sides    = !sync_side( crossing, { -9780.0f, -682.3f, 348.9f } ) && sync_side( crossing, { -9790.0f, -990.0f, -20.0f } ) &&
			                   sync_side( straight, { -9780.0f, -682.3f, 348.9f } );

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
					played.follow( tick, partner, 0, false );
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
			const bool                        good         = decided && commanded && linked && linked_none && sides && off && played && missed && found_linked;
			if( !good )
				std::printf( "    portal fallback: decided %d commanded %d (%s) linked %d (%s) none %d sides %d off %d played %d (landed %d delivered %d, %zu moves) missed %d linked "
				             "played %d\n",
				             decided, commanded, line.c_str( ), linked, linked_line.c_str( ), linked_none, sides, off, played, one.m_landed, two.m_delivered, moves, missed,
				             found_linked );
			return good;
		}

		// #1000, Wall Repulsion (mp_coop_paint_walljumps, P2SR_TEST_DEMOS):
		// the partner waits at airlock 1's second door (two func_doors,
		// run tick 865) and at the exit door (1307). In our game the doors'
		// Open arrives as open: the map writes open in lower case first (the
		// exit door's SetAnimation parameter), and the game's string pool
		// keeps that spelling for every Open. The exit door is a prop that
		// opens with SetAnimation open. Neither counted, and the partner
		// waited at the airlock for good.
		bool test_wall_repulsion_doors( ) {
			using namespace recorded_partner;
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;
			if( folder.empty( ) || !read_board_demo( folder, "85067", probe ) ) {
				std::printf( "    wall repulsion doors: skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return true;
			}
			// Zyntex (orange, 85067) and RealCreative (blue, host, 85066).
			replay_demo_t             demo;
			const bool                read = replay_of( folder, "85067", "85066", 1, demo );
			std::vector< run_hold_t > holds;
			run_holds( demo, holds );
			std::vector< const run_hold_t* > doors;
			for( const run_hold_t& hold : holds ) {
				if( hold.m_gate.m_kind != gate_kind_t::portal )
					doors.push_back( &hold );
			}
			const auto held = [ & ]( std::size_t index, std::int32_t tick, const char* name ) {
				return index < doors.size( ) && doors[ index ]->m_tick == tick && std::strcmp( doors[ index ]->m_gate.m_name, name ) == 0;
			};
			const bool run = read && demo.m_run_start == 303 && doors.size( ) == 3 && held( 0, 865, "airlock_1-door2-door_lower" ) &&
			                 held( 1, 865, "airlock_1-door2-door_upper" ) && held( 2, 1307, "@exit_door" );
			if( !run ) {
				std::printf( "    wall repulsion doors: run %d (%d, %zu holds)\n", read, demo.m_run_start, doors.size( ) );
				return false;
			}

			// played with the inputs our game sends, each at the run's own
			// opening: the partner goes through without waiting.
			hold_rig_t rig( demo );
			Replay&    replay = rig.m_replay;
			for( const run_hold_t* hold : doors )
				replay.hold( hold->m_tick, hold->m_gate, hold->m_after );
			constexpr std::int32_t start  = 1000;
			const auto             server = [ & ]( std::int32_t tick ) {
                return start + tick - demo.m_run_start;
			};
			const std::int32_t airlock = server( doors[ 0 ]->m_gate.m_open ), exit = server( doors[ 2 ]->m_gate.m_open );
			replay.start( start );
			std::int32_t last{ };
			for( std::int32_t tick = start; tick <= server( 1383 ); ++tick ) {
				if( tick == airlock ) {
					replay.gate_opened( "airlock_1-door2-door_lower", "func_door", "open", tick );
					replay.gate_opened( "airlock_1-door2-door_upper", "func_door", "open", tick );
				}
				if( tick == exit )
					replay.gate_opened( "@exit_door", "prop_dynamic", "SetAnimation", tick, "open" );
				player_state_t partner{ };
				partner.m_known = true;
				path_t at{ };
				path_at( demo.m_moments, replay.player_tick( tick ), at );
				partner.m_position = at.m_position;
				replay.follow( tick, partner, 0, false );
				last = replay.player_tick( tick );
			}
			bool opened = true;
			for( const replay_hold_t& hold : replay.holds( ) )
				opened = opened && hold.m_open;
			const bool through = opened && replay.waited( ) == 0 && last >= 1383;
			if( !through )
				std::printf( "    wall repulsion doors: opened %d, waited %d, at run tick %d\n", opened, replay.waited( ), last );
			return through;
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
			std::vector< run_hold_t > holds;
			run_holds( demo, holds );
			const partner_held_t held = *ball;
			Replay               replay;
			replay.set_sources( sources, "test" );
			replay.use( demo, 1 );
			const std::vector< demos::demo_moment_t >& moments   = replay.demo( ).m_moments;
			const std::int32_t                         run_start = replay.demo( ).m_run_start;
			for( const run_hold_t& hold : holds )
				replay.hold( hold.m_tick, hold.m_gate, hold.m_after );
			const std::int32_t start = 1000;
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
				replay.follow( tick, partner, 64, false );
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
				replay.follow( tick, partner, 0, false );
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

		// #1026, Vertical Flings (P2SR_TEST_DEMOS): the WR's blue (the host,
		// 95163) pressed race_button_1 at 953, and the dropper's cube it made
		// fell until it lay still, then blue took it at 1103. with orange
		// waiting at the exit door from 1008, Skip ahead moved blue from 1008
		// to 1072: 64 ticks the world's clock didn't skip, so our cube was
		// still 788 units up in the dropper at the pickup. the skip gains no
		// more than the cube lay still before the pickup, less the lead.
		bool test_skip_keeps_world_time( ) {
			using namespace recorded_partner;
			// a made-up run: something picked up at 1200 lay still from 1150.
			replay_demo_t                run = long_run( );
			std::vector< replay_hold_t > holds( 1 );
			holds[ 0 ].m_tick   = 1300;
			holds[ 0 ].m_ticks  = -1;
			holds[ 0 ].m_gate   = door_at( "@exit_door", 2820.0f );
			holds[ 0 ].m_opened = -1;
			partner_held_t held{ 40, 1200, 1250, {} };
			held.m_moved          = 1150;
			run.m_held            = { held };
			const bool short_gain = skip_landing( run, holds, 831, 1300 ) == -1;
			// still since before the run, or long enough: no limit.
			run.m_held[ 0 ].m_moved = run.m_run_start;
			const bool before_run   = skip_landing( run, holds, 831, 1300 ) == 1300;
			run.m_held[ 0 ].m_moved = 700;
			const bool still_long   = skip_landing( run, holds, 831, 1300 ) == 1300;
			// lay still for 200 ticks: a gain of 170.
			run.m_held[ 0 ].m_moved = 1000;
			const bool capped       = skip_landing( run, holds, 831, 1300 ) == 831 + 200 - skip_lead;

			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;
			bool              world_record = true;
			std::int32_t      moved{ -2 }, landing{ -2 };
			if( !folder.empty( ) && read_board_demo( folder, "95163", probe ) ) {
				replay_demo_t             demo;
				const bool                read = replay_of( folder, "95163", "95164", 0, demo );
				const auto                cube = std::find_if( demo.m_held.begin( ), demo.m_held.end( ), []( const partner_held_t& one ) {
                    return one.m_from >= 1100 && one.m_from <= 1106;
                } );
				std::vector< run_hold_t > found;
				run_holds( demo, found );
				std::vector< replay_hold_t > waits;
				for( const run_hold_t& one : found ) {
					replay_hold_t wait{ };
					wait.m_tick   = one.m_tick;
					wait.m_ticks  = -1;
					wait.m_gate   = one.m_gate;
					wait.m_opened = -1;
					waits.push_back( wait );
				}
				const auto exit = std::find_if( waits.begin( ), waits.end( ), []( const replay_hold_t& one ) {
					return std::strcmp( one.m_gate.m_name, "@exit_door" ) == 0;
				} );
				moved           = cube != demo.m_held.end( ) ? cube->m_moved : -1;
				landing         = exit != waits.end( ) ? skip_landing( demo, waits, 1008, exit->m_tick ) : -3;
				world_record    = read && moved > 953 && moved < 1103 && ( landing < 0 || landing - 1008 <= 1103 - moved - skip_lead );
			} else
				std::printf( "    skip keeps world time: Vertical Flings skipped (P2SR_TEST_DEMOS has no board demos)\n" );
			const bool good = short_gain && before_run && still_long && capped && world_record;
			if( !good )
				std::printf( "    skip keeps world time: short %d before %d long %d capped %d (%d); Vertical Flings' cube still from %d, landing from 1008 %d\n", short_gain, before_run,
				             still_long, capped, skip_landing( run, holds, 831, 1300 ), moved, landing );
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
			partner_held_t ball{ 109, 690, 695, { }, -2, 0, 688, { } };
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
				replay.clear_holds( );
				replay.start( 1000 );
				for( std::int32_t at = 1000; at <= 1000 + 120; ++at ) {
					player_state_t partner{ };
					partner.m_known    = true;
					partner.m_position = { static_cast< float >( replay.player_tick( at ) - 600 ), 0.0f, 0.0f };
					const std::int32_t moves = world.m_moves;
					replay.follow( at, partner, 0, false );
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
				runs = runs && caught != run.m_held.end( ) && std::strcmp( caught->m_name, "ball_fake" ) == 0 && flight_start( run, *caught, start, velocity ) &&
				       start.m_tick < caught->m_from;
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
			first.m_gates[ 1 ].m_open = 636;
			first.m_gates[ 1 ].m_close = 691;
			std::vector< run_hold_t > holds;
			run_holds( first, holds );
			const bool waits = std::any_of( holds.begin( ), holds.end( ), []( const run_hold_t& hold ) {
				return hold.m_step && std::strcmp( hold.m_gate.m_name, "lever_b-knob" ) == 0 && hold.m_tick < 640 && hold.m_after == 4;
			} );

			// the game: our levers 70 and 71; a press (Open) swings ours.
			struct lever_world_t {
				float                      m_own{ };    // its pitch
				float                      m_other{ };  // the other's
				std::int32_t               m_other_at{ -1 };  // the run tick the other's swings at
				std::int32_t               m_now{ };
				std::vector< std::int32_t > m_presses;  // run ticks
				std::int32_t                m_last{ };  // the last run tick it got to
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
				sources.m_entity = []( void* context, std::int32_t index, server_entity_t& entity ) {
					auto& game = *static_cast< lever_world_t* >( context );
					if( index != 70 && index != 71 )
						return false;
					entity         = { };
					entity.m_class = "func_door_rotating";
					entity.m_name  = index == 70 ? "lever_a-knob" : "LEVER_B-knob";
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
				Replay replay;
				replay_demo_t played = run ? *run : demo;
				replay.set_sources( sources, "test" );
				replay.use( played, 0 );
				replay.clear_holds( );
				if( held )
					replay.hold( 645, own, 2 );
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
					replay.follow( at, partner, 0, false );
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
				constexpr run_t runs_of[]{ { "184544", "184545", 1 }, { "184545", "184544", 0 }, { "111780", "111781", 1 }, { "111781", "111780", 0 }, { "67591", "67590", 1 },
					                       { "67590", "67591", 0 },   { "156179", "156180", 1 }, { "156180", "156179", 0 }, { "131850", "131849", 1 }, { "131849", "131850", 0 },
					                       { "160257", "160256", 1 }, { "160256", "160257", 0 }, { "95164", "95163", 1 },   { "95163", "95164", 0 },   { "124194", "124195", 1 },
					                       { "124195", "124194", 0 }, { "129453", "129454", 1 }, { "129454", "129453", 0 }, { "85067", "85066", 1 },   { "85066", "85067", 0 } };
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
					const bool right  = orange ? pairs.size( ) == 2 && std::strcmp( pairs[ 0 ].m_own.m_name, "lever_2b-push_button_knob" ) == 0 &&
					                                 std::strcmp( pairs[ 0 ].m_other.m_name, "lever_2a-push_button_knob" ) == 0 && pairs[ 0 ].m_use == 1992 &&
					                                 !pairs[ 0 ].m_theirs && std::strcmp( pairs[ 1 ].m_own.m_name, "lever_2a-push_button_knob" ) == 0 &&
					                                 pairs[ 1 ].m_use == 2002 && !pairs[ 1 ].m_theirs
					                               : pairs.empty( );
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

		bool test_catch_waits( ) {
			using namespace recorded_partner;
			const auto flight = []( std::int32_t from, std::int32_t to, const vector_t& start, const vector_t& end ) {
				std::vector< demos::demo_moment_t > places;
				for( std::int32_t tick = from; tick <= to; tick += 3 ) {
					const float          part = static_cast< float >( tick - from ) / static_cast< float >( to - from );
					demos::demo_moment_t place{ };
					place.m_tick     = tick;
					place.m_position = { start.m_x + ( end.m_x - start.m_x ) * part, start.m_y + ( end.m_y - start.m_y ) * part, start.m_z + ( end.m_z - start.m_z ) * part };
					places.push_back( place );
				}
				return places;
			};
			const vector_t       caught{ 95.0f, 0.0f, 40.0f };
			partner_held_t       ball{ 109, 690, 695, { }, -2, 0, 688, flight( 630, 688, { 95.0f, 600.0f, 40.0f }, caught ) };
			demos::demo_moment_t in_hand{ };
			in_hand.m_tick     = 690;
			in_hand.m_position = caught;
			ball.m_path.push_back( in_hand );
			partner_held_t rest = ball;
			rest.m_coming.clear( );
			partner_held_t nudged = ball;
			nudged.m_coming       = flight( 630, 688, { 95.0f, 100.0f, 40.0f }, caught );
			partner_held_t pushed = ball;
			pushed.m_coming       = flight( 630, 688, { 60.0f, 260.0f, 0.0f }, { 60.0f, 0.0f, 0.0f } );

			replay_demo_t demo = walking_run( );
			std::int32_t  tick{ };
			vector_t      place{ };
			const bool    judged = catch_hold( demo, ball, tick, place ) && tick == 660 && place.m_y > 250.0f && place.m_y < 350.0f && !catch_hold( demo, rest, tick, place ) &&
			                    !catch_hold( demo, nudged, tick, place ) && !catch_hold( demo, pushed, tick, place );

			struct catch_world_t {
				outcome_world_t m_outcomes;
				vector_t        m_ball{ 95.0f, 600.0f, 40.0f };
			} world;
			replay_sources_t sources = outcome_sources( world.m_outcomes );
			sources.m_context        = &world;
			sources.m_run            = []( void*, const char* ) {
                return true;
			};
			sources.m_entity = []( void* context, std::int32_t index, server_entity_t& entity ) {
				if( index != 50 )
					return false;
				entity            = { };
				entity.m_class    = "prop_weighted_cube";
				entity.m_position = static_cast< catch_world_t* >( context )->m_ball;
				return true;
			};
			demo.m_held = { ball };
			Replay replay;
			replay.set_sources( sources, "test" );
			replay.use( demo, 0 );
			replay.clear_holds( );
			const bool kept = replay.holds( ).size( ) == 1 && replay.holds( )[ 0 ].m_tick == 660 && replay.holds( )[ 0 ].m_gate.m_kind == gate_kind_t::catches;
			replay.start( 1000 );
			const auto follow = [ & ]( std::int32_t from, std::int32_t to ) {
				for( std::int32_t at = from; at <= to; ++at ) {
					player_state_t partner{ };
					partner.m_known    = true;
					partner.m_position = { static_cast< float >( replay.player_tick( at ) - 600 ), 0.0f, 0.0f };
					replay.follow( at, partner, 0, false );
				}
			};
			// ours comes 30 ticks late: the wait ends as it gets to the run's place.
			follow( 1000, 1089 );
			const std::int32_t waiting = replay.player_tick( 1089 );
			world.m_ball               = place;
			follow( 1090, 1095 );
			const bool waited = waiting == 660 && replay.holds( )[ 0 ].m_open && replay.waited( ) >= 29 && replay.waited( ) <= 31 && replay.player_tick( 1095 ) > 660;
			// the WR's: orange's catch of a ball_fake (1109) at 1724, waited
			// for on its flight between 1634 and 1694.
			bool              world_record = true;
			std::int32_t      wr_tick{ -1 };
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;
			if( !folder.empty( ) && read_board_demo( folder, "129453", probe ) ) {
				replay_demo_t bridge;
				const bool    read = replay_of( folder, "129453", "129454", 1, bridge );
				const auto    fake = std::find_if( bridge.m_held.begin( ), bridge.m_held.end( ), []( const partner_held_t& one ) {
                    return one.m_entity == 1109 && one.m_from == 1724;
                } );
				vector_t      there{ };
				world_record = read && fake != bridge.m_held.end( ) && catch_hold( bridge, *fake, wr_tick, there ) && wr_tick >= 1634 && wr_tick <= 1694 &&
				               std::fabs( there.m_x + 768.0f ) < 2.0f;
			}
			if( !( judged && kept && waited && world_record ) )
				std::printf( "    catch waits: judged %d (tick %d) kept %d waited %d (at %d, %d ticks) world record %d (%d)\n", judged, tick, kept, waited, waiting,
				             replay.waited( ), world_record, wr_tick );
			return judged && kept && waited && world_record;
		}

		bool test_portal_moved_opens( ) {
			using namespace recorded_partner;
			gate_t portal       = named( "orange portal 1", gate_kind_t::portal );
			portal.m_portal     = 1;
			portal.m_position   = { -10242.6f, -544.0f, 56.0f };
			const bool function = moved_to( portal, "prop_portal", "NewLocation", "-10242.600 -544.000 56.000 0.000 270.000 0.000" ) &&
			                      moved_to( portal, "prop_portal", "newlocation", "-10230 -544 60 0 270 0" ) &&
			                      !moved_to( portal, "prop_portal", "NewLocation", "-10142.6 -544.0 56.0 0 270 0" ) &&
			                      !moved_to( portal, "prop_portal", "SetActivatedState", "-10242.6 -544.0 56.0 0 270 0" ) &&
			                      !moved_to( portal, "prop_weighted_cube", "NewLocation", "-10242.6 -544.0 56.0 0 270 0" ) &&
			                      !moved_to( portal, "prop_portal", "NewLocation", "-10242.6 -544.0" ) &&
			                      !moved_to( named( "@exit_door", gate_kind_t::door ), "prop_portal", "NewLocation", "0 0 0 0 0 0" );

			hold_rig_t rig;
			rig.m_replay.hold( 620, portal, 0 );
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1100 );
			rig.m_replay.gate_opened( "", "prop_portal", "NewLocation", 1100, "-10142.600 -544.000 56.000 0.000 270.000 0.000" );
			const bool elsewhere = !rig.m_replay.holds( )[ 0 ].m_open && rig.m_replay.holds( )[ 0 ].m_opened < 0;
			rig.m_replay.gate_opened( "", "prop_portal", "NewLocation", 1101, "-10242.600 -544.000 56.000 0.000 270.000 0.000" );
			rig.follow( 1101, 1110 );
			const bool opened = rig.m_replay.holds( )[ 0 ].m_open && rig.m_replay.waited( ) == 81;
			if( !( function && elsewhere && opened ) )
				std::printf( "    portal moved opens: function %d elsewhere %d opened %d (waited %d)\n", function, elsewhere, opened, rig.m_replay.waited( ) );
			return function && elsewhere && opened;
		}

		constexpr test_t tests[]{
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
		    { "partner gates skip landing", test_skip_landing },
		    { "partner gates skip ahead", test_skip_ahead },
		    { "partner gates per-map list", test_map_gates },
		    { "partner gates hold gives up", test_hold_gives_up },
		    { "partner gates outcome commands", test_outcome_commands },
		    { "partner gates world record outcomes", test_world_record_outcomes },
		    { "partner gates use through portals", test_use_through_portals },
		    { "partner gates fling crushers outcomes", test_fling_crushers_outcomes },
		    { "partner gates portal fallback", test_portal_fallback },
		    { "partner gates wall repulsion doors", test_wall_repulsion_doors },
		    { "partner gates bridge testing ball", test_bridge_testing_ball },
		    { "partner gates portal moved opens", test_portal_moved_opens },
		    { "partner gates shot waits", test_shot_waits },
		    { "partner gates catch waits", test_catch_waits },
		    { "partner gates ball flight", test_ball_flight },
		    { "partner gates press together", test_press_together },
		    { "partner gates pickup comes later", test_pickup_comes_later },
		    { "partner gates skip keeps world time", test_skip_keeps_world_time },
		};
	}

	// partner gate tests go here, in this file only.
	test_table_t partner_gates_tests( ) noexcept {
		return make_table( tests );
	}
}
