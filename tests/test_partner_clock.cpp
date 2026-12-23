#include "demo_files/demo_entities.h"
#include "demo_files/demo_gates.h"
#include "demo_files/demo_presses.h"
#include "recorded_partner/falls.h"
#include "recorded_partner/press_ticks.h"
#include "recorded_partner/replay.h"
#include "files.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "user_data.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <filesystem>
#include <string>
#include <vector>

// the partner's clock (#1497, docs/recorded_partner.md): the links
// played against our game, Exact playback and savestates; and the run's gates, portals and outcomes read
// from its demos (#962, #1004).
namespace {
	std::atomic< std::size_t > g_allocations{ };
}

// every allocation of the test program, counted for the clock's
// no-allocation test.
void* operator new( std::size_t size ) {
	++g_allocations;

	if( void* memory = std::malloc( size ? size : 1 ) )
		return memory;

	throw std::bad_alloc( );
}

void operator delete( void* memory ) noexcept {
	std::free( memory );
}

void operator delete( void* memory, std::size_t ) noexcept {
	std::free( memory );
}

namespace p2sr::tests {
	namespace {
		std::size_t allocations( ) noexcept {
			return g_allocations.load( );
		}

		using demos::gate_change_t;
		using demos::gate_kind_t;
		using demos::gate_prop_t;
		using demos::gate_t;

		// feeds a GateTracker one entity's props, packet by packet.
		struct feed_t {
			demos::GateTracker           m_tracker;
			std::vector< gate_change_t > m_changes;
			std::uint8_t                 m_seen{ demos::seen_by_blue };

			void prop( std::int32_t entity, const char* class_name, const char* name, std::uint32_t type,
			           std::int64_t integer, float number = 0.0f, bool baseline = false ) {
				demos::send_prop_t prop{ };
				prop.m_type = type;
				prop.m_name = name;
				demos::prop_value_t value{ };
				value.m_integer = integer;
				value.m_float   = number;
				m_tracker.prop( entity, class_name, prop, value, baseline );
			}

			void text( std::int32_t entity, const char* class_name, const char* name, const char* text,
			           bool baseline = false ) {
				demos::send_prop_t prop{ };
				prop.m_type = demos::prop_string;
				prop.m_name = name;
				demos::prop_value_t value{ };
				copy_text( value.m_text, text );
				m_tracker.prop( entity, class_name, prop, value, baseline );
			}

			void origin( std::int32_t entity, const char* class_name, const vector_t& at,
			             const char* name = "m_vecOrigin" ) {
				demos::send_prop_t prop{ };
				prop.m_type = demos::prop_vector;
				prop.m_name = name;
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
			const bool changed =
			    feed.m_changes.size( ) == 2 && feed.m_changes[ 0 ].m_tick == 110 &&
			    feed.m_changes[ 0 ].m_prop == gate_prop_t::sequence && feed.m_changes[ 0 ].m_value == 1 &&
			    std::strcmp( feed.m_changes[ 0 ].m_name, "airlock_1-door1-upper_panel_1" ) == 0 &&
			    feed.m_changes[ 0 ].m_position.m_y == 32.0f && feed.m_changes[ 0 ].m_entity == 30 &&
			    feed.m_changes[ 0 ].m_kind == gate_kind_t::door && feed.m_changes[ 0 ].m_seen == demos::seen_by_blue &&
			    feed.m_changes[ 1 ].m_tick == 170 && feed.m_changes[ 1 ].m_prop == gate_prop_t::playback_rate &&
			    feed.m_changes[ 1 ].m_value == 1;

			// another class in the same index starts afresh: its first value is no change.
			feed.text( 30, "CBaseAnimating", "m_iName", "team_door-door" );
			feed.prop( 30, "CBaseAnimating", "m_nSequence", demos::prop_int, 4 );
			feed.packet( 180 );

			const bool fresh = feed.m_changes.size( ) == 2;
			if( !( first && changed && fresh ) )
				std::printf( "    door changes: first %d changed %d (%zu) fresh %d\n", first, changed,
				             feed.m_changes.size( ), fresh );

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

			const bool ok = feed.m_changes.size( ) == 4 && gates.size( ) == 2 && fizz &&
			                fizz->m_kind == gate_kind_t::fizzler && fizz->m_open == 210 && fizz->m_close == 220 &&
			                stairs && stairs->m_kind == gate_kind_t::mover && stairs->m_open == 220 &&
			                stairs->m_close == 250 && !find_gate( gates, "crusher_1_fizzler" ) &&
			                !find_gate( gates, "" );
			if( !ok )
				std::printf( "    fizzler and mover: %zu changes, %zu gates\n", feed.m_changes.size( ), gates.size( ) );

			return ok;
		}

		// a portal placed, placed again elsewhere while up, and gone: each
		// placement is a gate of whose portal it is, closed by the next.
		bool test_portals( ) {
			feed_t      feed;
			const char* portal = "CProp_Portal";
			const auto  handle = []( std::int64_t index ) { return index | ( std::int64_t{ 5 } << 11 ); };
			feed.prop( 50, portal, "m_bActivated", demos::prop_int, 0 );
			feed.prop( 50, portal, "m_bIsPortal2", demos::prop_int, 1 );
			feed.prop( 50, portal, "m_hFiredByPlayer", demos::prop_int,
			           static_cast< std::int64_t >( demos::no_handle ) );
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

			const bool ok = feed.m_changes.size( ) == 3 && gates.size( ) == 2 && first && first->m_open == 310 &&
			                first->m_close == 330 && first->m_owner == 2 && first->m_position.m_x == 10.0f && second &&
			                second->m_open == 330 && second->m_close == 340 && second->m_position.m_x == 400.0f &&
			                second->m_kind == gate_kind_t::portal;
			if( !ok )
				std::printf( "    portals: %zu changes, %zu gates\n", feed.m_changes.size( ), gates.size( ) );

			return ok;
		}

		// a portal on a panel (#1570): its origin and rotation are from the
		// panel, its place and facing in the world come apart. off the panel
		// again it isn't placed anew.
		bool test_portal_on_panel( ) {
			feed_t         feed;
			const char*    portal = "CProp_Portal";
			const vector_t place{ -1661.0f, 384.0f, 355.0f };
			feed.prop( 50, portal, "m_bActivated", demos::prop_int, 0 );
			feed.packet( 300 );
			feed.prop( 50, portal, "m_bActivated", demos::prop_int, 1 );
			feed.origin( 50, portal, { -0.5f, 0.0f, 3.0f } );
			feed.origin( 50, portal, place, "m_ptOrigin" );
			feed.origin( 50, portal, { 0.0f, -90.0f, 0.0f }, "m_qAbsAngle" );
			feed.origin( 50, portal, { 0.0f, 180.0f, 0.0f }, "m_angRotation" );
			feed.packet( 310 );
			feed.origin( 50, portal, { -1661.0f, 384.0f, 350.0f } );
			feed.packet( 320 );

			const std::vector< gate_t > gates = demos::gates_from( feed.m_changes );

			const bool ok = gates.size( ) == 1 && gates[ 0 ].m_position.m_x == place.m_x &&
			                gates[ 0 ].m_position.m_y == place.m_y && gates[ 0 ].m_position.m_z == place.m_z &&
			                gates[ 0 ].m_angles.m_y == -90.0f;
			if( !ok )
				std::printf( "    portal on a panel: %zu gates\n", gates.size( ) );

			return ok;
		}

		// gates on a moving parent (#1573): their origin and rotation are from
		// it, so they are where it is at each change, through its own parent
		// too. on a model's attachment the place isn't known.
		bool test_gate_on_parent( ) {
			feed_t      feed;
			const char* fizzler = "CTriggerPortalCleanser";
			const char* mover   = "CFuncMoveLinear";
			const auto  add     = [ & ]( std::int32_t entity, const char* name, std::int32_t parent,
                                    std::int64_t attachment ) {
                feed.text( entity, fizzler, "m_iName", name );
                feed.prop( entity, fizzler, "m_bDisabled", demos::prop_int, 1 );
                feed.origin( entity, fizzler, { 192.0f, 0.0f, -4.0f } );
                feed.prop( entity, fizzler, "moveparent", demos::prop_int, parent );
                feed.prop( entity, fizzler, "m_iParentAttachment", demos::prop_int, attachment );
			};

			const auto turn_off = [ & ]( std::int32_t tick ) {
				for( const std::int32_t entity : { 9, 10, 11 } )
					feed.prop( entity, fizzler, "m_bDisabled", demos::prop_int, 0 );

				feed.packet( tick - 5 );

				for( const std::int32_t entity : { 9, 10, 11 } )
					feed.prop( entity, fizzler, "m_bDisabled", demos::prop_int, 1 );

				feed.packet( tick );
			};

			// the children come before their parents, turned 90 to the left.
			add( 9, "on_mover", 98, 0 );
			add( 10, "on_both", 99, 0 );
			add( 11, "on_arm", 98, 1 );
			feed.origin( 98, mover, { 576.0f, 640.0f, 384.0f } );
			feed.origin( 98, mover, { 0.0f, 90.0f, 0.0f }, "m_angRotation" );
			feed.prop( 98, mover, "moveparent", demos::prop_int, demos::no_handle );
			feed.origin( 99, mover, { 0.0f, 10.0f, 0.0f } );
			feed.origin( 99, mover, { 0.0f, 90.0f, 0.0f }, "m_angRotation" );
			feed.prop( 99, mover, "moveparent", demos::prop_int, 98 );
			feed.packet( 100 );
			turn_off( 110 );
			feed.origin( 98, mover, { 576.0f, 640.0f, 314.0f } );  // it alone moves
			turn_off( 120 );

			const std::vector< gate_t > gates = demos::gates_from( feed.m_changes );
			const auto                  at    = [ & ]( const char* name, std::size_t nth, const vector_t& place ) {
                const gate_t* gate = find_gate( gates, name, nth );

                const bool same = gate && std::fabs( gate->m_position.m_x - place.m_x ) < 0.01f &&
                                  std::fabs( gate->m_position.m_y - place.m_y ) < 0.01f &&
                                  std::fabs( gate->m_position.m_z - place.m_z ) < 0.01f;
                if( !same )
                    std::printf( "    %s %zu: (%.2f %.2f %.2f)\n", name, nth,
                                 gate ? static_cast< double >( gate->m_position.m_x ) : 0.0,
                                 gate ? static_cast< double >( gate->m_position.m_y ) : 0.0,
                                 gate ? static_cast< double >( gate->m_position.m_z ) : 0.0 );

                return same;
			};

			bool ok = at( "on_mover", 0, { 576.0f, 832.0f, 380.0f } );
			ok      = at( "on_mover", 1, { 576.0f, 832.0f, 310.0f } ) && ok;
			ok      = at( "on_both", 0, { 374.0f, 640.0f, 380.0f } ) && ok;
			ok      = at( "on_both", 1, { 374.0f, 640.0f, 310.0f } ) && ok;

			return at( "on_arm", 0, { } ) && ok;
		}

		// a button on a moving parent (#1573, Infinifling Train's claw_1):
		// pressed where its parent is by then.
		bool test_press_on_parent( ) {
			demos::PressTracker                  tracker;
			std::vector< demos::press_change_t > changes;
			const auto send = [ & ]( std::int32_t entity, const char* class_name, const char* name,
			                         std::int64_t integer, const vector_t& vector = { } ) {
				demos::send_prop_t prop{ };
				prop.m_name = name;
				demos::prop_value_t value{ };
				value.m_integer = integer;
				value.m_vector  = vector;
				tracker.prop( entity, class_name, prop, value, false );
			};

			send( 9, "CDynamicProp", "m_vecOrigin", 0, { 0.0f, -2.0f, -4.0f } );
			send( 9, "CDynamicProp", "moveparent", 98 );
			send( 9, "CDynamicProp", "m_nSequence", 1 );
			send( 98, "CFuncMoveLinear", "m_vecOrigin", 0, { 1088.0f, -1218.0f, 560.0f } );
			tracker.packet( 100, changes );
			send( 98, "CFuncMoveLinear", "m_vecOrigin", 0, { 1088.0f, -1218.0f, 680.0f } );
			send( 9, "CDynamicProp", "m_nSequence", 2 );
			tracker.packet( 110, changes );

			return changes.size( ) == 1 && changes[ 0 ].m_down && changes[ 0 ].m_position.m_x == 1088.0f &&
			       changes[ 0 ].m_position.m_y == -1220.0f && changes[ 0 ].m_position.m_z == 676.0f;
		}

		// a floor button tapped between two packets (Team Retrieval's button1):
		// the same animation, started twice.
		bool test_press_tapped( ) {
			demos::PressTracker                  tracker;
			std::vector< demos::press_change_t > changes;
			const auto packet = [ & ]( std::int32_t tick, std::int64_t sequence, std::int64_t started ) {
				for( const auto& [ name, integer ] :
				     { std::pair{ "m_nSequence", sequence }, std::pair{ "m_nNewSequenceParity", started } } ) {
					demos::send_prop_t prop{ };
					prop.m_name = name;
					demos::prop_value_t value{ };
					value.m_integer = integer;
					tracker.prop( 64, "CPropFloorButton", prop, value, false );
				}

				tracker.packet( tick, changes );
			};

			packet( 100, 1, 7 );
			packet( 110, 1, 1 );
			const bool tapped = changes.size( ) == 2 && changes[ 0 ].m_down && !changes[ 1 ].m_down &&
			                    changes[ 0 ].m_tick == 110 && changes[ 1 ].m_tick == 110;
			packet( 120, 2, 2 );

			return tapped && changes.size( ) == 3 && changes[ 2 ].m_down;
		}

		gate_change_t change( std::int32_t tick, std::int32_t entity, const char* name, gate_prop_t prop,
		                      std::int64_t value, std::uint8_t seen, const vector_t& at = { } ) {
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
			const bool merged = changes.size( ) == 6 && changes[ 0 ].m_tick == 696 &&
			                    changes[ 0 ].m_seen == ( blue | orange ) && changes[ 2 ].m_tick == 885 &&
			                    changes[ 2 ].m_seen == orange && changes.back( ).m_tick == 1000;

			const std::vector< gate_t > gates = demos::gates_from( changes );
			const gate_t*               door  = find_gate( gates, "airlock_1-door1" );
			const gate_t*               again = find_gate( gates, "airlock_1-door1", 1 );
			const gate_t*               exit  = find_gate( gates, "@exit_door" );

			const bool doors = gates.size( ) == 3 && door && door->m_open == 696 && door->m_close == 913 &&
			                   door->m_position.m_x == -704.0f && door->m_position.m_y == 0.0f &&
			                   door->m_position.m_z == -512.0f && door->m_seen == ( blue | orange ) && again &&
			                   again->m_open == 1000 && again->m_close == -1 && exit && exit->m_open == 885 &&
			                   exit->m_kind == gate_kind_t::door && exit->m_seen == orange &&
			                   std::strcmp( demos::gate_kind_name( gate_kind_t::fizzler ), "fizzler" ) == 0;
			if( !( merged && doors ) )
				std::printf( "    merge and doors: merged %d (%zu) doors %d (%zu)\n", merged, changes.size( ), doors,
				             gates.size( ) );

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
			const bool read = demos::read_gate_changes( demo.data( ), demo.size( ), demos::seen_by_blue, changes ) &&
			                  changes.empty( );

			std::vector< std::uint8_t > broken = demo_bytes( "mp_coop_doors", 200 );
			add_coop_start( broken, 1 );
			add_frame( broken, 2, 100 );
			add_int( broken, 1000 );  // a packet longer than the file
			const bool refused = !demos::read_gate_changes( broken.data( ), broken.size( ), demos::seen_by_blue,
			                                                changes );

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

		bool replay_of( const std::string& folder, const char* id, const char* other, std::int32_t slot,
		                recorded_partner::replay_demo_t& demo ) {
			std::string bytes, other_bytes;

			if( !read_board_demo( folder, id, bytes ) || !read_board_demo( folder, other, other_bytes ) ||
			    !recorded_partner::read_replay( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ),
			                                    slot, 0, demo ) )
				return false;

			const auto* other_data = reinterpret_cast< const std::uint8_t* >( other_bytes.data( ) );
			recorded_partner::share_timer( other_data, other_bytes.size( ), demo );

			if( !recorded_partner::share_gates( other_data, other_bytes.size( ), demo ) ||
			    !recorded_partner::share_outcomes( other_data, other_bytes.size( ), demo ) )
				return false;

			demos::robot_track_t partner, hosts;

			if( demo.m_lag > 0 &&
			    demos::read_robot_track( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ),
			                             demo.m_robot, partner ) &&
			    demos::read_robot_track( other_data, other_bytes.size( ), demo.m_robot, hosts ) )
				demos::take_grounds( partner, hosts );

			recorded_partner::time_presses( demo, partner );
			return true;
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
			const bool                      lasers_ok   = lasers_read && lasers.m_run_start == 321 && door1 &&
			                       near_tick( door1->m_open, 680 ) && near_tick( door1->m_close, 897 ) &&
			                       door1->m_seen == both && door2 && near_tick( door2->m_open, 945 ) &&
			                       door2->m_close == -1 && exit && near_tick( exit->m_open, 1348 ) &&
			                       exit->m_seen == both && stairs && near_tick( stairs->m_open, 1291 ) && blue1 &&
			                       near_tick( blue1->m_open, 554 ) && blue1->m_owner == 1 && blue2 &&
			                       near_tick( blue2->m_open, 604 ) && orange1 && near_tick( orange1->m_open, 520 ) &&
			                       orange1->m_owner == 2 && count_gates( gates, "airlock_1-door1" ) == 1 &&
			                       count_gates( gates, "@exit_door" ) == 1;

			// Laser Crusher: Nate (host, blue, 156180) and Lathil (guest,
			// orange, 156179, without the timer); the partner plays orange.
			recorded_partner::replay_demo_t crusher;
			const bool                      crusher_read = replay_of( folder, "156179", "156180", 1, crusher );
			const gate_t*                   crusher_exit = find_gate( crusher.m_gates, "@exit_door" );

			const bool crusher_ok = crusher_read && crusher.m_run_start == 384 && crusher_exit &&
			                        crusher_exit->m_open == 885 && crusher_exit->m_open - crusher.m_run_start == 501 &&
			                        crusher_exit->m_seen == both && count_gates( crusher.m_gates, "@exit_door" ) == 1 &&
			                        find_gate( crusher.m_gates, "orange portal 1" ) &&
			                        !find_gate( crusher.m_gates, "blue portal 1" );
			if( !( lasers_ok && crusher_ok ) ) {
				for( const recorded_partner::replay_demo_t* demo : { &lasers, &crusher } ) {
					std::printf( "    %s gates (run start %d):\n", demo->m_map, demo->m_run_start );

					for( const gate_t& gate : demo->m_gates )
						std::printf( "      %s %s open %d close %d at %.0f %.0f %.0f owner %d seen %d\n",
						             demos::gate_kind_name( gate.m_kind ), gate.m_name, gate.m_open, gate.m_close,
						             static_cast< double >( gate.m_position.m_x ),
						             static_cast< double >( gate.m_position.m_y ),
						             static_cast< double >( gate.m_position.m_z ), gate.m_owner, gate.m_seen );
				}
			}

			return lasers_ok && crusher_ok;
		}

		// a gate by name and kind.
		gate_t named( const char* name, gate_kind_t kind ) {
			gate_t gate{ };
			copy_text( gate.m_name, name );
			gate.m_kind  = kind;
			gate.m_close = -1;

			return gate;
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
				demo.m_moments.push_back(
				    { tick, { into, 0.0f, 0.0f }, { 60.0f, 0.0f, 0.0f }, command.m_angles, 0, 0, tick } );
			}

			demo.m_run_start = 600;
			demo.m_lag       = 0;

			return demo;
		}

		struct hold_rig_t {
			struct field_t {
				std::int32_t m_entity;
				const char*  m_name;
				std::int64_t m_value;
			};

			recorded_partner::Replay   m_replay;
			command_source_fn_t        m_source{ };
			void*                      m_source_context{ };
			std::vector< std::string > m_signals;
			bool                       m_moved{ };     // the last move was a teleport
			vector_t                   m_moved_to{ };  // where the last move (a teleport or a placement) put it
			vector_t                   m_velocity{ };  // and with what velocity
			std::uint32_t              m_placements{ };

			// the game's entities by index (no class: none), the data map fields
			// some have, one field's value for any of them (m_field null: none),
			// and the runner, watched each tick when known.
			std::vector< server_entity_t > m_entities = std::vector< server_entity_t >( 64 );
			const char*                    m_field{ };
			std::int64_t                   m_value{ };
			std::vector< field_t >         m_fields;
			player_state_t                 m_runner{ };

			// what a sweep of the partner's body hits (-1: nothing), and
			// whether there is a floor under it.
			std::int32_t m_in_way{ -1 };
			bool         m_floor{ true };
			float        m_floor_from{ -1e6f };  // nothing under this height
			bool         m_trace{ true };        // the game has the sweep
			std::int32_t m_under{ -1 };          // what a sweep of the runner's wider body hits

			// off its track, where the game has the player and how fast.
			player_state_t m_loose{ };
			bool           m_grounded{ };  // on its run: our body is on the ground

			// holds: the game moves its entities (m_move).
			explicit hold_rig_t( recorded_partner::replay_demo_t demo = walking_run( ), bool holds = false ) {
				recorded_partner::replay_sources_t sources{ };

				if( holds )
					sources.m_move = []( void* context, std::int32_t index, const vector_t* position, const vector_t*,
					                     const vector_t* ) {
						static_cast< hold_rig_t* >( context )
						    ->m_entities[ static_cast< std::size_t >( index ) ]
						    .m_position = *position;

						return true;
					};

				sources.m_set_source = []( void* context, std::int32_t, command_source_fn_t source,
				                           void* source_context ) {
					auto& rig            = *static_cast< hold_rig_t* >( context );
					rig.m_source         = source;
					rig.m_source_context = source_context;

					return true;
				};

				sources.m_teleport = []( void* context, std::int32_t, const vector_t* position, const vector_t*,
				                         const vector_t* velocity ) {
					auto& rig   = *static_cast< hold_rig_t* >( context );
					rig.m_moved = position != nullptr;

					if( position )
						rig.m_moved_to = *position;

					if( velocity )
						rig.m_velocity = *velocity;

					return true;
				};

				sources.m_place = []( void* context, std::int32_t, const vector_t& position,
				                      const vector_t& velocity ) {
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

				sources.m_entity = []( void* context, std::int32_t index, server_entity_t& entity ) {
					const auto& rig = *static_cast< hold_rig_t* >( context );
					if( index < 0 || static_cast< std::size_t >( index ) >= rig.m_entities.size( ) ||
					    !rig.m_entities[ index ].m_class )
						return false;

					entity = rig.m_entities[ index ];
					return true;
				};

				sources.m_field = []( void* context, std::int32_t index, const char* field, std::int64_t& value ) {
					const auto& rig = *static_cast< hold_rig_t* >( context );
					for( const field_t& field_of : rig.m_fields ) {
						if( field_of.m_entity == index && std::strcmp( field_of.m_name, field ) == 0 ) {
							value = field_of.m_value;
							return true;
						}
					}

					// the door's part.
					if( index == 6 && std::strcmp( field, "m_hOwnerEntity" ) == 0 ) {
						value = 5;
						return true;
					}

					// the runner is on nothing the game names.
					if( index == 2 && std::strcmp( field, "m_hGroundEntity" ) == 0 ) {
						value = -1;
						return true;
					}

					if( !rig.m_field || std::strcmp( field, rig.m_field ) != 0 || index < 0 ||
					    static_cast< std::size_t >( index ) >= rig.m_entities.size( ) ||
					    !rig.m_entities[ index ].m_class )
						return false;

					value = rig.m_value;
					return true;
				};

				sources.m_sweep = []( void* context, const vector_t& from, const vector_t&, const vector_t&,
				                      const vector_t& maxs, const std::int32_t* only, std::size_t count, std::int32_t,
				                      sweep_t& out ) {
					const auto& rig = *static_cast< hold_rig_t* >( context );
					if( !rig.m_trace )
						return false;

					out = { };

					const auto sought = maxs.m_x > recorded_partner::body_half ? rig.m_under : rig.m_in_way;
					out.m_hit         = only ? std::find( only, only + count, sought ) != only + count
					                         : rig.m_floor && from.m_z >= rig.m_floor_from &&
                                           maxs.m_z <= 1.0f;  // nothing but a floor is in the world
					out.m_entity      = out.m_hit && only ? rig.m_in_way : 0;

					return true;
				};

				sources.m_set_damage = []( void* context, std::int32_t player, std::uint8_t mode ) {
					static_cast< hold_rig_t* >( context )->m_value = mode;
					return player == 0;
				};

				sources.m_context = this;
				m_replay.set_sources( sources, "test" );
				recorded_partner::partner_signal_t ping{ };
				ping.m_tick    = 630;
				ping.m_command = "ping";
				demo.m_signals.push_back( ping );
				m_replay.use( demo, 0 );
			}

			void set( std::int32_t entity, const char* name, std::int64_t value ) {
				for( field_t& field_of : m_fields ) {
					if( field_of.m_entity == entity && std::strcmp( field_of.m_name, name ) == 0 ) {
						field_of.m_value = value;
						return;
					}
				}

				m_fields.push_back( { entity, name, value } );
			}

			player_command_t command( std::int32_t tick ) {
				player_command_t made{ };
				m_source( m_source_context, tick, made );

				return made;
			}

			// the server's ticks from first to last followed, the player on
			// its run, or where the game has it.
			void follow( std::int32_t first, std::int32_t last ) {
				for( std::int32_t tick = first; tick <= last; ++tick ) {
					player_state_t player{ };
					player.m_position = { static_cast< float >( m_replay.player_tick( tick ) - 600 ), 0.0f, 0.0f };
					player.m_grounded = m_grounded;

					if( m_replay.fell( ) != recorded_partner::body_reason_t::none )
						player = m_loose;

					player.m_known = true;
					if( m_runner.m_known )
						m_replay.watch( m_runner );

					m_replay.follow( tick, player );
				}
			}
		};

		// the run of a level still to start (held until the recorded one's tick): the
		// player stands there with none of its commands, then plays from its first.
		bool test_starts_later( ) {
			using namespace recorded_partner;
			hold_rig_t rig;
			rig.m_replay.start( starts_later );
			rig.follow( 900, 999 );
			const player_command_t before = rig.command( 1000 );
			const bool             stands = rig.m_placements == 0 && !rig.m_moved && rig.m_signals.empty( ) &&
			                    before.m_forward == 0.0f && before.m_buttons == 0;
			rig.m_replay.timer_started( 1000 );
			rig.follow( 1000, 1010 );
			const bool plays = rig.m_replay.track( ) == 610.0 && rig.m_placements > 0 &&
			                   rig.command( 1011 ).m_forward != 0.0f;

			// before the run's own tick it knows when that will be.
			hold_rig_t held;
			held.m_replay.start( starts_later );
			held.follow( 500, 599 );
			const bool waits = held.m_placements == 0 && held.m_signals.empty( ) &&
			                   held.command( 600 ).m_forward != 0.0f;
			held.m_replay.timer_started( 600 );
			held.follow( 600, 610 );

			const bool on = held.m_replay.track( ) == 610.0 && held.m_placements > 0;
			if( !( stands && plays && waits && on ) )
				std::printf( "    starts later: stands %d, plays %d from %.1f; waits %d, on %d\n", stands, plays,
				             rig.m_replay.track( ), waits, on );

			return stands && plays && waits && on;
		}

		// what the run's client used goes to our server as ours: a map's
		// button by the run's index, a carried object as a pickup finds it,
		// through our portal for the run's; none when ours isn't there.
		bool test_uses_ours( ) {
			using namespace recorded_partner;
			const auto played = []( std::int16_t used, std::int16_t through, bool ours, bool swap ) {
				replay_demo_t demo = walking_run( );
				demo.m_commands[ 50 ].m_command.m_buttons |= button_use;
				demo.m_commands[ 50 ].m_command.m_used         = used;
				demo.m_commands[ 50 ].m_command.m_used_through = through;
				demos::gate_t portal{ };
				portal.m_kind   = demos::gate_kind_t::portal;
				portal.m_entity = 124;
				portal.m_owner  = 1;
				portal.m_portal = 1;
				portal.m_open   = 610;
				portal.m_close  = -1;
				demo.m_gates.push_back( portal );
				partner_held_t cube{ };
				cube.m_entity = 32;
				cube.m_from   = 652;
				cube.m_to     = 690;
				cube.m_path.push_back( { 652, { 60.0f, 0.0f, 40.0f }, { }, { }, 0, 0, 652 } );
				demo.m_held.push_back( cube );
				hold_rig_t rig( std::move( demo ) );
				rig.m_replay.set_swap_portals( swap );

				if( ours ) {
					rig.m_entities[ 20 ].m_class    = "prop_button";
					rig.m_entities[ 33 ].m_class    = "prop_weighted_cube";
					rig.m_entities[ 33 ].m_position = { 62.0f, 0.0f, 40.0f };
					rig.m_entities[ 1 ].m_class     = "player";
					rig.m_entities[ 1 ].m_weapon    = 10;
					rig.m_entities[ 10 ].m_class    = "weapon_portalgun";
					rig.m_entities[ 10 ].m_linkage  = 1;

					for( const std::int32_t index : { 11, 12 } ) {
						rig.m_entities[ index ].m_class   = "prop_portal";
						rig.m_entities[ index ].m_linkage = 1;
						rig.m_entities[ index ].m_second  = index == 12;
					}
				}

				rig.m_replay.start( 1000 );
				return rig.command( 1050 );
			};

			const auto is = []( const player_command_t& command, std::int32_t used, std::int32_t through ) {
				return ( command.m_buttons & button_use ) != 0 && command.m_used == used &&
				       command.m_used_through == through;
			};

			const bool good = is( played( 20, 0, true, false ), 20, 0 ) && is( played( 32, 0, true, false ), 33, 0 ) &&
			                  is( played( 20, 124, true, false ), 20, 11 ) &&
			                  is( played( 20, 124, true, true ), 20, 12 ) &&
			                  is( played( 20, 125, true, false ), 0, 0 ) && is( played( 20, 0, false, false ), 0, 0 ) &&
			                  is( played( 32, 0, false, false ), 0, 0 ) && is( played( 0, 0, true, false ), 0, 0 );
			if( !good )
				std::printf(
				    "    uses ours: %d %d, cube %d, through %d, swapped %d, unknown portal %d, none of ours %d\n",
				    played( 20, 0, true, false ).m_used, played( 20, 0, true, false ).m_buttons,
				    played( 32, 0, true, false ).m_used, played( 20, 124, true, false ).m_used_through,
				    played( 20, 124, true, true ).m_used_through, played( 20, 125, true, false ).m_used,
				    played( 20, 0, false, false ).m_used );

			return good;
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

                return replay.follow( tick, player );
			};

			bool walked = true;

			for( std::int32_t tick = 1000; tick <= 1050; ++tick )
				walked = walked && follow( tick, static_cast< float >( tick - 1000 ) ) == follow_t::none &&
				         !rig.m_moved;

			const bool through = follow( 1051, 50.0f ) == follow_t::none && rig.m_moved &&
			                     std::fabs( rig.m_moved_to.m_x - 1001.0f ) < 0.001f && replay.jumps( ) == 1;

			const bool on = follow( 1052, 1001.0f ) == follow_t::none && !rig.m_moved &&
			                std::fabs( rig.m_moved_to.m_x - 1002.0f ) < 0.001f && replay.jumps( ) == 1;
			if( !( started && walked && through && on ) )
				std::printf( "    through a portal: started %d walked %d through %d (%.1f) on %d\n", started, walked,
				             through, static_cast< double >( rig.m_moved_to.m_x ), on );

			return started && walked && through && on;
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
			const bool  relays =
			    relay_command( press, 1, nullptr, at, relay ) &&
			    has( relay, R"(FindByNameNearest("button_fling_1",Vector(4040.00,-470.50,160.00),64))" ) &&
			    has( relay, "OnPressed p2sr_outcome:FireUser4:p2sr 1 110 1:0:-1" ) &&
			    has( relay, "OnUnPressed p2sr_outcome:FireUser4:p2sr 1 110 0:0:-1" ) &&
			    relay_command( pickup, 0, "prop_weighted_cube", at, ball ) &&
			    has( ball, R"(FindByClassnameNearest("prop_weighted_cube",Vector(1.00,2.00,3.00),32))" ) &&
			    has( ball, "OnPhysGunPickup p2sr_outcome:FireUser4:p2sr 0 49 1:0:-1" ) &&
			    has( ball, "OnPhysGunDrop" ) && !relay_command( portal, 1, nullptr, at, none ) &&
			    !relay_command( press, 2, nullptr, at, none ) && !relay_command( pickup, 0, nullptr, at, none );
			partner_outcome_t bad = press;
			copy_text( bad.m_name, sizeof( bad.m_name ), "a\"b" );
			const bool refused = !relay_command( bad, 1, nullptr, at, quoted ) &&
			                     !deliver_command( bad, 1, nullptr, at, quoted );

			// an unnamed button (#1521): the one of its class where the run's stood.
			partner_outcome_t unnamed = press;
			unnamed.m_name[ 0 ]       = '\0';
			std::string by_class;
			const bool  placed =
			    relay_command( unnamed, 1, "prop_button", unnamed.m_position, by_class ) && by_class.size( ) < 512 &&
			    has( by_class, R"(FindByClassnameNearest("prop_button",Vector(4040.00,-470.50,160.00),32))" ) &&
			    !relay_command( unnamed, 1, nullptr, at, none );

			const auto delivers = [ & ]( outcome_kind_t kind, const char* part ) {
				partner_outcome_t one = kind == outcome_kind_t::pickup || kind == outcome_kind_t::drop ? pickup : press;
				one.m_kind            = kind;

				return deliver_command( one, 1, "prop_weighted_cube", at, line ) && has( line, part ) &&
				       has( line, player_script( 1 ) );
			};

			const bool delivered = delivers( outcome_kind_t::press, R"("PressIn","",0,)" ) &&
			                       delivers( outcome_kind_t::release, R"("PressOut","",0,)" ) &&
			                       delivers( outcome_kind_t::use, R"("Use","",0,)" ) &&
			                       delivers( outcome_kind_t::pickup, R"("Use","",0,)" ) &&
			                       delivers( outcome_kind_t::drop, R"("ForceDropPhysObjects")" ) &&
			                       !deliver_command( portal, 1, nullptr, at, line );

			std::int32_t slot{ -1 }, entity{ -1 };
			bool         down{ };

			const bool heard = relay_heard( "p2sr_outcome", "FireUser4", "p2sr 1 110 1", slot, entity, down ) &&
			                   slot == 1 && entity == 110 && down &&
			                   relay_heard( "P2SR_OUTCOME", "fireuser4", "p2sr 0 49 0", slot, entity, down ) &&
			                   slot == 0 && entity == 49 && !down &&
			                   !relay_heard( "other", "FireUser4", "p2sr 1 110 1", slot, entity, down ) &&
			                   !relay_heard( "p2sr_outcome", "FireUser1", "p2sr 1 110 1", slot, entity, down ) &&
			                   !relay_heard( "p2sr_outcome", "FireUser4", "p2sr 2 110 1", slot, entity, down ) &&
			                   !relay_heard( "p2sr_outcome", "FireUser4", "p2sr 1 110 1 2", slot, entity, down ) &&
			                   !relay_heard( "p2sr_outcome", "FireUser4", "p2sr 1 110", slot, entity, down ) &&
			                   !relay_heard( "p2sr_outcome", "FireUser4", nullptr, slot, entity, down );
			if( !( relays && refused && placed && delivered && heard ) )
				std::printf(
				    "    outcome commands: relays %d (%s) refused %d placed %d (%s) delivered %d (%s) heard %d\n",
				    relays, relay.c_str( ), refused, placed, by_class.c_str( ), delivered, line.c_str( ), heard );

			return relays && refused && placed && delivered && heard;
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

			constexpr pair_t pairs[]{
			    { "Doors", "184544", "184545" },          { "Buttons", "111780", "111781" },
			    { "Lasers", "67591", "67590" },           { "Laser Crusher", "156179", "156180" },
			    { "Flings", "131850", "131849" },         { "Infinifling", "160257", "160256" },
			    { "Vertical Flings", "95164", "95163" },  { "Fling Crushers", "124194", "124195" },
			    { "Bridge Testing", "129453", "129454" }, { "Wall Repulsion", "85067", "85066" } };
			bool all = true;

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
					std::printf( "    world record outcomes: %s read %d, %zu outcomes\n", pair.m_map, read,
					             demo.m_outcomes.size( ) );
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

			const std::vector< gate_t > gates{ portal( 1, 1, 0.0f, 10 ), portal( 1, 2, 1000.0f, 10 ),
			                                   portal( 2, 1, 2000.0f, 10 ) };
			const vector_t              eye{ 30.0f, 0.0f, 0.0f };
			const auto near = []( float value, float wanted ) { return std::fabs( value - wanted ) < 0.01f; };

			bool good = near( use_distance( gates, 20, eye, { 1060.0f, 0.0f, 0.0f } ),
			                  90.0f ) &&  // through blue's pair
			            near( use_distance( gates, 5, eye, { 1060.0f, 0.0f, 0.0f } ), 1030.0f ) &&  // not placed yet
			            near( use_distance( gates, 20, eye, { 2050.0f, 0.0f, 0.0f } ),
			                  1080.0f ) &&  // blue's 1 and orange's 1 aren't a pair
			            near( use_distance( gates, 20, eye, { 40.0f, 0.0f, 0.0f } ), 10.0f );  // straight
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
				return std::any_of( demo.m_outcomes.begin( ), demo.m_outcomes.end( ),
				                    [ entity ]( const partner_outcome_t& outcome ) {
					                    return outcome.m_kind == outcome_kind_t::use && outcome.m_entity == entity;
				                    } );
			};

			replay_demo_t orange, blue;

			const bool read = replay_of( folder, "111780", "111781", 1, orange ) &&
			                  replay_of( folder, "111781", "111780", 0, blue );
			if( !read || !used( orange, 44 ) || !used( orange, 43 ) || used( orange, 50 ) || !used( blue, 50 ) ||
			    !used( blue, 59 ) || used( blue, 44 ) ) {
				std::printf( "    use through portals: Buttons read %d, orange 44 %d 43 %d, blue 50 %d 59 %d\n", read,
				             used( orange, 44 ), used( orange, 43 ), used( blue, 50 ), used( blue, 59 ) );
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
			sources.m_set_source = []( void*, std::int32_t, command_source_fn_t, void* ) { return true; };
			sources.m_teleport   = []( void*, std::int32_t, const vector_t*, const vector_t*, const vector_t* ) {
                return true;
			};

			sources.m_place = []( void*, std::int32_t, const vector_t&, const vector_t& ) { return true; };
			sources.m_run   = []( void* context, const char* line ) {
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
		// leaves. The pair on the run's own ticks: the door opens on its tick.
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

			const bool listed = read && door && door->m_open == 687 && presses.size( ) == 4 &&
			                    is( 0, outcome_kind_t::press, 681 ) && is( 1, outcome_kind_t::release, 683 ) &&
			                    is( 2, outcome_kind_t::press, 687 ) && is( 3, outcome_kind_t::release, 691 ) && !blue;
			if( !listed ) {
				std::printf( "    fling crushers outcomes: read %d door %d, %zu of button_fling_1, blue's %d:\n", read,
				             door ? door->m_open : -1, presses.size( ), blue );

				for( const partner_outcome_t& outcome : demo.m_outcomes )
					std::printf( "      %d %s %s %d\n", outcome.m_tick, outcome_kind_name( outcome.m_kind ),
					             outcome.m_name, outcome.m_entity );

				return false;
			}

			// played: our game makes the first press and nothing more.
			outcome_world_t        world;
			Replay                 replay;
			constexpr std::int32_t start     = 1000;
			const std::int32_t     run_start = demo.m_run_start;
			const auto             server    = [ & ]( std::int32_t tick ) { return start + tick - run_start; };
			replay.set_sources( outcome_sources( world ), "test" );
			replay.use( demo, 1 );
			replay.start( start );
			char first[ 48 ];
			std::snprintf( first, sizeof( first ), "p2sr 1 %d 1", presses[ 0 ]->m_entity );

			for( std::int32_t tick = start; tick <= server( 700 ); ++tick ) {
				if( tick == server( 681 ) )
					replay.heard( "p2sr_outcome", "FireUser4", first, tick );

				player_state_t partner{ };
				partner.m_known = true;
				path_t at{ };
				path_at( replay.demo( ).m_moments, replay.player_tick( tick ), at );
				partner.m_position = at.m_position;
				replay.follow( tick, partner );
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

			const bool played = armed && presses[ 0 ]->m_landed == server( 681 ) && done.size( ) == 3 &&
			                    done[ 0 ] == "out" && done[ 1 ] == "in" && done[ 2 ] == "out" &&
			                    presses[ 1 ]->m_delivered == server( 684 ) &&
			                    presses[ 2 ]->m_delivered == server( 688 ) &&
			                    presses[ 3 ]->m_delivered == server( 692 ) && replay.outcomes_landed( ) == 1;
			if( !played )
				std::printf( "    fling crushers outcomes: armed %d, first landed %d, %zu done, delivered %d %d (%u "
				             "landed %u delivered %u missed)\n",
				             armed, presses[ 0 ]->m_landed, done.size( ), presses[ 1 ]->m_delivered,
				             presses[ 2 ]->m_delivered, replay.outcomes_landed( ), replay.outcomes_delivered( ),
				             replay.outcomes_missed( ) );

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
			const bool decided        = portal_lands( first, 0, { 120.0f, 0.0f, 0.0f }, 620 ) &&
			                     portal_lands( first, 0, { 100.0f, 0.0f, 0.0f }, 620 - outcome_early ) &&
			                     !portal_lands( first, 1, { 100.0f, 0.0f, 0.0f }, 620 ) &&
			                     !portal_lands( first, 0, { 100.0f, 51.0f, 0.0f }, 620 ) &&
			                     !portal_lands( first, 0, { 100.0f, 0.0f, 0.0f }, 620 + outcome_late + 1 ) &&
			                     portal_fallback( landed, known, 947 ) == portal_fallback_t::landed &&
			                     portal_fallback( second, known, -1 ) == portal_fallback_t::place &&
			                     portal_fallback( second, none, -1 ) == portal_fallback_t::no_portal &&
			                     portal_fallback( second, known, 947 ) == portal_fallback_t::linked &&
			                     portal_fallback( second, none, 947 ) == portal_fallback_t::linked;
			std::string       line, refused;
			partner_outcome_t press = first;
			press.m_kind            = outcome_kind_t::press;

			// as player 1, whichever robot has the controls (#1009).
			const bool commanded =
			    place_portal_command( second, portal_fallback_t::place, known, -1, line ) &&
			    line.rfind( "cmd1 script ", 0 ) == 0 &&
			    line.find( R"(FindByClassnameNearest("prop_portal",Vector(260.00,0.00,64.00),8))" ) !=
			        std::string::npos &&
			    line.find( R"("NewLocation","200.000 0.000 64.000 -90.000 0.000 0.000",0,null,null)" ) !=
			        std::string::npos &&
			    line.find( "p2sr_f" ) == std::string::npos &&
			    !place_portal_command( press, portal_fallback_t::place, known, -1, refused ) &&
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
				bool            m_placed{ };
			} linked_world;
			const entity_fn_t linked_entities = []( void* context, std::int32_t index, server_entity_t& entity ) {
				entity            = { };
				const auto& world = *static_cast< linked_world_t* >( context );

				if( index == 2 ) {
					entity.m_class  = "player";
					entity.m_weapon = world.m_gun ? 60 : -1;
				}
				else if( index == 60 || index == 61 ) {
					entity.m_class   = "weapon_portalgun";
					entity.m_linkage = index == 60 ? 2 : 1;
				}
				else if( index == 124 || index == 936 || index == 939 || index == 947 ) {
					entity.m_class   = "prop_portal";
					entity.m_linkage = index == 936 || index == 939 ? 1 : 2;
					entity.m_second  = index == 939 || index == 947;
					entity.m_placed  = index != 947 && world.m_placed;
				}
				else
					return false;

				return true;
			};

			std::string linked_line;
			const bool  linked =
			    linked_portal( linked_entities, &linked_world, 1, 1 ) == 124 &&
			    linked_portal( linked_entities, &linked_world, 1, 2 ) == 947 &&
			    linked_portal( linked_entities, &linked_world, 0, 2 ) == -1 &&
			    linked_portal( nullptr, &linked_world, 1, 2 ) == -1 &&
			    place_portal_command( second, portal_fallback_t::linked, none, 947, linked_line ) &&
			    linked_line.rfind( "cmd1 script ", 0 ) == 0 &&
			    linked_line.find( R"({::p2sr_o<-p2sr_f(Entities.FindByClassname(null,"prop_portal"),947)})" ) !=
			        std::string::npos &&
			    linked_line.find( R"("NewLocation","200.000 0.000 64.000 -90.000 0.000 0.000",0,null,null)" ) !=
			        std::string::npos &&
			    linked_line.find( "FindByClassnameNearest" ) == std::string::npos && linked_line.size( ) < 512;
			linked_world.m_gun     = false;
			const bool linked_none = linked_portal( linked_entities, &linked_world, 1, 2 ) == -1;
			linked_world.m_gun     = true;

			// our shot's portal far from the run's in its turn: placed for it on
			// the run's tick (#1009).
			const bool off = misplaced( second, 1, { 260.0f, 0.0f, 64.0f }, 640 - outcome_early ) &&
			                 misplaced( second, 1, { 260.0f, 0.0f, 64.0f }, 640 + outcome_late ) &&
			                 !misplaced( second, 1, { 200.0f, 40.0f, 64.0f }, 640 ) &&
			                 !misplaced( second, 0, { 260.0f, 0.0f, 64.0f }, 640 ) &&
			                 !misplaced( second, 1, { 260.0f, 0.0f, 64.0f }, 640 + outcome_late + 1 ) &&
			                 !misplaced( first, 1, { 260.0f, 0.0f, 64.0f }, 620 );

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
					played.follow( tick, partner );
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

			const bool played = one.m_landed == start + 20 && two.m_landed < 0 && two.m_misplaced &&
			                    two.m_delivered == start + 42 && moves == 1 &&
			                    moved.find( "Vector(260.00,0.00,64.00)" ) != std::string::npos &&
			                    replay.outcomes_landed( ) == 1 && replay.outcomes_delivered( ) == 1 &&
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
			const bool missed = alone.outcomes_missed( ) == 1 && alone.outcomes_delivered( ) == 0 &&
			                    empty.m_lines.empty( );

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
			const std::vector< std::string >& lines = linked_world.m_outcomes.m_lines;
			const bool found_linked                 = pair.outcomes_delivered( ) == 1 && pair.outcomes_missed( ) == 0 &&
			                          lines.size( ) == 1 &&
			                          lines[ 0 ].find( "prop_portal\"),947)" ) != std::string::npos;

			// the run's death took its portals down: the one of ours still up
			// goes, once, and the other robot's stays.
			replay_demo_t dying = walking_run( );
			dying.m_outcomes    = { second };
			dying.m_deaths      = { 610 };
			linked_world.m_outcomes.m_lines.clear( );
			linked_world.m_placed = true;
			pair.use( dying, 1 );
			pair.start( start );
			follow( pair, start, start + 9 );
			const bool kept = lines.empty( );
			follow( pair, start + 10, start + 20 );
			const bool closed = kept && lines.size( ) == 1 && lines[ 0 ] == close_portal_command( 124 ) &&
			                    lines[ 0 ].find( "\"Fizzle\"" ) != std::string::npos;

			const bool good = decided && commanded && linked && linked_none && off && played && missed &&
			                  found_linked && closed;
			if( !good )
				std::printf( "    portal fallback: decided %d commanded %d (%s) linked %d (%s) none %d off %d played "
				             "%d (landed %d delivered %d, %zu moves) missed %d linked "
				             "played %d closed %d\n",
				             decided, commanded, line.c_str( ), linked, linked_line.c_str( ), linked_none, off, played,
				             one.m_landed, two.m_delivered, moves, missed, found_linked, closed );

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
			const auto ball = std::find_if( demo.m_held.begin( ), demo.m_held.end( ), []( const partner_held_t& one ) {
				return one.m_from >= 1500 && one.m_from <= 1510;
			} );

			const bool run = read && door && door->m_open == 1535 && ball != demo.m_held.end( ) && ball->m_to == 1531 &&
			                 !ball->m_path.empty( ) && ball->m_path.back( ).m_tick == 1528 &&
			                 door->m_open - ball->m_to <= 4;
			if( !run ) {
				std::printf( "    bridge testing ball: run %d (%d, %d)\n", run, door ? door->m_open : -1,
				             ball != demo.m_held.end( ) ? ball->m_to : -1 );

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
			sources.m_set_source = []( void*, std::int32_t, command_source_fn_t, void* ) { return true; };
			sources.m_teleport   = []( void* context, std::int32_t, const vector_t* position, const vector_t*,
                                     const vector_t* ) {
                auto& game = *static_cast< world_t* >( context );

                if( position ) {
                    game.m_partner = *position;
                    ++game.m_teleports;
                }

                return true;
			};

			sources.m_place  = []( void*, std::int32_t, const vector_t&, const vector_t& ) { return true; };
			sources.m_entity = []( void* context, std::int32_t index, server_entity_t& entity ) {
				if( index != 32 )
					return false;

				entity            = { };
				entity.m_class    = "prop_weighted_cube";
				entity.m_position = static_cast< world_t* >( context )->m_ball;

				return true;
			};

			sources.m_move = []( void* context, std::int32_t index, const vector_t* position, const vector_t*,
			                     const vector_t* ) {
				auto& game = *static_cast< world_t* >( context );

				if( index != 32 || !position )
					return false;

				game.m_ball = *position;
				++game.m_moves;

				return true;
			};

			sources.m_context         = &world;
			const partner_held_t held = *ball;
			demo.m_falls.clear( );  // only what the hold moves is counted
			Replay replay;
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

			const auto   ticks = [ & ]( std::int32_t tick ) { return start + tick - run_start; };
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
				replay.follow( tick, partner );

				// the run's ball was in the socket by 1531 and the door opened
				// at 1535, a tick before the runner was at it: ours is put
				// back at the socket at once after the teleport, in front of
				// the partner along its view (#1515).
				if( distance( world.m_ball, socket ) < 48.0f && replay.player_tick( tick ) <= 1531 )
					door_open = true;

				if( went_on < 0 && replay.player_tick( tick ) > 1565 )
					went_on = tick;
			}

			// left to the game's hold while it held it (#1524), and put back once,
			// at once after the teleport left it behind.
			const bool carried = before > 500.0f && world.m_teleports == 1 && world.m_moves == 1 && door_open &&
			                     went_on > 0 && went_on - ticks( 1565 ) < 120;
			if( !carried )
				std::printf( "    bridge testing ball: %.0f before, %d teleports, %d moves, the ball %.0f from the "
				             "socket, door %d, went on %d\n",
				             static_cast< double >( before ), world.m_teleports, world.m_moves,
				             static_cast< double >( distance( world.m_ball, socket ) ), door_open, went_on );

			return carried;
		}

		// a floor button too far from the player goes down under the ball in its
		// hands (Separation's), and comes up again; out of its hands it isn't its press.
		bool test_held_object_presses( ) {
			using namespace recorded_partner;
			const auto presses = []( std::int32_t let_go ) {
				replay_demo_t                    demo = walking_run( );
				demos::press_change_t            change{ };
				partner_held_t                   held{ };
				std::vector< partner_outcome_t > outcomes;
				change.m_tick     = 640;
				change.m_entity   = 219;
				change.m_kind     = demos::press_kind_t::touch;
				change.m_down     = true;
				change.m_position = { 160.0f, 0.0f, 0.0f };
				demo.m_presses.push_back( change );
				change.m_tick = 650;
				change.m_down = false;
				demo.m_presses.push_back( change );
				held.m_entity = 50;
				held.m_from   = 620;
				held.m_to     = let_go;
				held.m_path.push_back( { 620, { 90.0f, 0.0f, 40.0f }, { }, { }, 0, 0, 620 } );
				held.m_path.push_back(
				    { let_go, { 90.0f + static_cast< float >( let_go - 620 ), 0.0f, 40.0f }, { }, { }, 0, 0, let_go } );
				demo.m_held.push_back( held );
				outcomes_from( demo, nullptr, outcomes );

				return std::count_if( outcomes.begin( ), outcomes.end( ), []( const partner_outcome_t& outcome ) {
					return ( outcome.m_kind == outcome_kind_t::press && outcome.m_tick == 640 ) ||
					       ( outcome.m_kind == outcome_kind_t::release && outcome.m_tick == 650 );
				} );
			};

			return presses( 660 ) == 2 && presses( 630 ) == 0;
		}

		// #1009: a portal the client moved to a portal gate's place with
		// NewLocation (a driven player's portal placed for it, #1007) opens
		// the partner's hold there as a shot would; one elsewhere, another
		// input or another class doesn't.
		// #1009: Buttons' dropper cube comes some ticks later in our game than
		// in the run; at the run's pickup ours, in the run's own index, is
		// still 226 units above. it is put where the run took it and picked
		// up for the partner. one that is near it but not in its hands (a ball its
		// use missed) is too, and one in them is its own already.
		bool pickup_comes( float above, bool held ) {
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
				vector_t        m_cube;
				bool            m_held;
				std::int32_t    m_moves{ };
			} world{ { }, { 30.0f, 0.0f, 64.0f + above }, held };
			replay_sources_t sources = outcome_sources( world.m_outcomes );
			sources.m_entity         = []( void* context, std::int32_t index, server_entity_t& entity ) {
                if( index != 32 )
                    return false;
                entity            = { };
                entity.m_class    = "prop_weighted_cube";
                entity.m_position = static_cast< world_t* >( context )->m_cube;

                return true;
			};

			sources.m_field = []( void* context, std::int32_t index, const char* name, std::int64_t& value ) {
				value = static_cast< world_t* >( context )->m_held ? 32 : -1;
				return index == 2 && std::strcmp( name, "m_hAttachedObject" ) == 0;
			};

			sources.m_move = []( void* context, std::int32_t index, const vector_t* position, const vector_t*,
			                     const vector_t* ) {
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
				replay.follow( tick, partner );
			}

			const auto used = std::any_of( world.m_outcomes.m_lines.begin( ), world.m_outcomes.m_lines.end( ),
			                               [ above ]( const std::string& line ) {
				                               return line.find( R"("Use","",0,)" ) != std::string::npos &&
				                                      line.find( above > match_reach ? "Vector(30.00,0.00,64.00)"
				                                                                     : "Vector(30.00,0.00,84.00)" ) !=
				                                          std::string::npos;
			                               } );
			const partner_outcome_t& done = replay.demo( ).m_outcomes[ 0 ];

			const bool good = ( world.m_moves >= 1 ) == ( above > match_reach ) && ( done.m_delivered >= 0 ) == !held &&
			                  ( done.m_landed >= 0 ) == held && !done.m_missed && used == !held;
			if( !good )
				std::printf( "    pickup comes later: %d moves, delivered %d, missed %d, used %d, %zu lines\n",
				             world.m_moves, done.m_delivered, done.m_missed, used, world.m_outcomes.m_lines.size( ) );

			return good;
		}

		bool test_pickup_comes_later( ) {
			return pickup_comes( 226.0f, false ) && pickup_comes( 20.0f, false ) && pickup_comes( 20.0f, true );
		}

		// a client's clock that went back: every tick has an older command with no
		// key down, which isn't the one played.
		void double_ticks( std::vector< demos::demo_usercmd_t >& commands ) {
			std::vector< demos::demo_usercmd_t > both;

			for( const demos::demo_usercmd_t& command : commands ) {
				demos::demo_usercmd_t older = command;
				older.m_command.m_number -= 1000;
				older.m_command.m_buttons = 0;
				both.push_back( older );
				both.push_back( command );
			}

			commands = both;
		}

		// a guest's jumps on the ticks its robot took off on: Vertical Flings'
		// orange, on the floor in the run's packets up to 634 and 585, off it
		// from 635 and 586.
		bool test_jump_ticks( ) {
			using namespace recorded_partner;
			struct place_t {
				float m_z;
				float m_rise;
			};

			// the path's places from the tick five before the first packet off the
			// ground on, and the ticks its jump key was down on. its client's clock
			// skipped the ticks after hole up to the first packet off the ground.
			const auto jumps = []( std::int32_t off, std::initializer_list< place_t > places,
			                       std::initializer_list< std::int32_t > pressed, bool jumped, std::int32_t from,
			                       std::int32_t to, std::int32_t hole = 700, bool twice = false ) {
				replay_demo_t demo = walking_run( );
				std::int32_t  tick = 0;

				for( demos::demo_usercmd_t& command : demo.m_commands ) {
					command.m_command.m_number = command.m_tick;
					command.m_command.m_buttons =
					    std::find( pressed.begin( ), pressed.end( ), command.m_tick ) != pressed.end( ) ? button_jump
					                                                                                    : 0u;
				}

				for( const place_t& place : places ) {
					demos::demo_moment_t& moment =
					    demo.m_moments[ static_cast< std::size_t >( off - 5 + tick++ - 600 ) ];
					moment.m_position.m_z = place.m_z;
					moment.m_velocity.m_z = place.m_rise;
				}

				// the server had the commands up to from by the first packet, up to
				// to by the second.
				demo.m_packets       = { { 0, off - 3, from }, { 0, off + 2, to } };
				demo.m_runner_states = { { off - 3, -1.0f, false, true }, { off + 2, -1.0f, false, false, jumped } };
				demos::robot_track_t track{ };
				track.m_grounds = { { off - 20, -1 }, { off - 4, 0 }, { off, -1 } };
				demo.m_commands.erase( std::remove_if( demo.m_commands.begin( ), demo.m_commands.end( ),
				                                       [ & ]( const demos::demo_usercmd_t& command ) {
					                                       return command.m_tick > hole && command.m_tick <= off + 2;
				                                       } ),
				                       demo.m_commands.end( ) );

				if( twice )
					double_ticks( demo.m_commands );

				time_presses( demo, track );
				std::vector< std::int32_t > down;

				for( const demos::demo_usercmd_t& command : demo.m_commands ) {
					if( ( command.m_command.m_buttons & button_jump ) != 0 &&
					    demos::usercmd_at( demo.m_commands, command.m_tick ) == &command )
						down.push_back( command.m_tick );
				}

				return down;
			};

			using ticks_t = std::vector< std::int32_t >;

			// pressed at 632 while its path still lands: on 634, where it took off.
			const std::initializer_list< place_t > landing{ { -186.4f, -91.0f }, { -188.9f, -32.0f },
			                                                { -191.5f, 27.0f },  { -192.0f, 86.0f },
			                                                { -188.5f, 131.0f }, { -182.8f, 175.0f } };
			const ticks_t                          late = jumps( 635, landing, { 632, 633, 635 }, true, 631, 635 );
			const ticks_t                          fell = jumps( 635, landing, { 632, 633, 635 }, false, 631, 635 );

			// a press the server had before the first packet didn't make it.
			const ticks_t old = jumps( 635, landing, { 630 }, true, 631, 635 );

			// its path rises before the robot did (586), or after it (Multifling's
			// 1146): the first tick off the floor. two units over it are still on
			// it (Laser Crusher's 818).
			const ticks_t early = jumps( 686,
			                             { { -192.0f, 37.0f },
			                               { -192.0f, 56.0f },
			                               { -192.0f, 74.0f },
			                               { -188.7f, 122.0f },
			                               { -184.6f, 170.0f } },
			                             { 684, 686 }, true, 680, 686 );
			const ticks_t flat  = jumps( 646,
			                             { { 64.0f, 0.0f },
			                               { 64.0f, 0.0f },
			                               { 64.0f, 0.0f },
			                               { 64.0f, 0.0f },
			                               { 64.0f, 0.0f },
			                               { 64.0f, 0.0f },
			                               { 66.2f, 66.0f } },
			                             { 643, 644 }, true, 641, 647 );
			const ticks_t near  = jumps( 618,
			                             { { 0.0f, 13.0f },
			                               { 0.0f, 25.0f },
			                               { 0.0f, 38.0f },
			                               { 0.7f, 83.0f },
			                               { 1.7f, 128.0f },
			                               { 3.8f, 173.0f } },
			                             { 617, 618, 620 }, true, 616, 619 );

			// no command of its own there (Separation's 449): one more is made.
			const ticks_t hole  = jumps( 635, landing, { 632, 633, 635 }, true, 631, 633, 633 );
			const ticks_t twice = jumps( 635, landing, { 632, 633, 635 }, true, 631, 635, 700, true );

			const bool same = hole == ticks_t{ 634 } && twice == ticks_t{ 634, 635 } && late == ticks_t{ 634, 635 } &&
			                  fell == ticks_t{ 632, 633, 635 } && old == ticks_t{ 630 } &&
			                  early == ticks_t{ 684, 686 } && flat == ticks_t{ 647 } && near == ticks_t{ 618, 620 };
			if( !same ) {
				for( const ticks_t& got : { late, fell, old, early, flat, near, hole, twice } ) {
					std::printf( "    jump ticks:" );

					for( const std::int32_t tick : got )
						std::printf( " %d", tick );

					std::printf( "\n" );
				}
			}

			return same;
		}

		// a guest's presses go on the ticks its server ran them on: commands
		// numbered as their ticks, with keys down from each first tick to its
		// second, the packets and the portals (2, attack2) its host saw come up.
		bool test_press_ticks( ) {
			using namespace recorded_partner;
			using ticks_t = std::vector< std::int32_t >;
			struct keys_t {
				std::int32_t m_from;
				std::int32_t m_to;
			};

			const auto run = []( std::initializer_list< keys_t > keys, std::vector< demos::server_tick_t > packets,
			                     std::initializer_list< std::int32_t > portals, std::uint32_t button = button_attack2,
			                     std::uint8_t seen = demos::seen_by_blue ) {
				replay_demo_t demo = walking_run( );
				demo.m_robot       = robot_t::orange;
				demo.m_packets     = std::move( packets );

				for( demos::demo_usercmd_t& command : demo.m_commands ) {
					command.m_command.m_number  = command.m_tick;
					command.m_command.m_buttons = std::any_of( keys.begin( ), keys.end( ),
					                                           [ & ]( const keys_t& key ) {
						                                           return command.m_tick >= key.m_from &&
						                                                  command.m_tick <= key.m_to;
					                                           } )
					                                  ? button
					                                  : 0u;
				}

				for( const std::int32_t open : portals ) {
					demos::gate_t gate{ };
					gate.m_kind   = demos::gate_kind_t::portal;
					gate.m_owner  = portal_owner( robot_t::orange );
					gate.m_portal = 2;
					gate.m_open   = open;
					gate.m_seen   = seen;
					demo.m_gates.push_back( gate );
				}

				return demo;
			};

			const auto timed = []( replay_demo_t demo ) {
				time_presses( demo, { } );
				ticks_t down;

				for( const demos::demo_usercmd_t& command : demo.m_commands ) {
					if( command.m_command.m_buttons != 0 )
						down.push_back( command.m_tick );
				}

				return down;
			};

			bool       good  = true;
			const auto check = [ & ]( const char* what, const ticks_t& got, const ticks_t& wanted ) {
				if( got == wanted )
					return;

				good = false;
				std::printf( "    press ticks: %s:", what );

				for( const std::int32_t tick : got )
					std::printf( " %d", tick );

				std::printf( "\n" );
			};

			// had by 647 (Fling Crushers' orange 560 on 559), with its view; also
			// where its client's clock skipped the tick, or went back over it.
			replay_demo_t early = run( { { 650, 651 } }, { { 0, 645, 640 }, { 0, 649, 655 } }, { 648 } );
			check( "early", timed( early ), { 647 } );
			replay_demo_t viewed = early;
			time_presses( viewed, { } );
			good = good && demos::usercmd_at( viewed.m_commands, 647 )->m_command.m_angles.m_y == 50.0f;
			replay_demo_t skipped = early;
			skipped.m_commands.erase( skipped.m_commands.begin( ) + 46, skipped.m_commands.begin( ) + 50 );
			check( "skipped", timed( skipped ), { 647 } );
			replay_demo_t twice = early;
			double_ticks( twice.m_commands );
			check( "twice", timed( twice ), { 647 } );

			// a press on a command that no tick plays.
			for( demos::demo_usercmd_t& command : early.m_commands )
				command.m_command.m_number += 100;

			demos::demo_usercmd_t older = early.m_commands[ 50 ];
			older.m_command.m_number    = 650;

			for( demos::demo_usercmd_t& command : early.m_commands )
				command.m_command.m_buttons = 0;

			early.m_commands.insert( early.m_commands.begin( ) + 50, older );
			check( "unplayed", timed( early ), { 647 } );

			// without its portal in the host's demo no later than its packet shows.
			check( "untold",
			       timed( run( { { 650, 651 } }, { { 0, 645, 640 }, { 0, 649, 655 } }, { 648 }, button_attack2,
			                   demos::seen_by_orange ) ),
			       { 648 } );

			// had late: on 652 by its portal (Vertical Flings' orange 748), else as
			// far between its packets as its command.
			const std::vector< demos::server_tick_t > late{ { 0, 648, 646 }, { 0, 656, 650 } };
			check( "late", timed( run( { { 650, 650 } }, late, { 653 } ) ), { 652 } );
			check( "late, no portal", timed( run( { { 650, 650 } }, late, { } ) ), { 655 } );

			// quick taps stay taps (Paint Rat Maze's orange uses from 1066 on), and a
			// portal is one's only.
			const std::vector< demos::server_tick_t > steady{ { 0, 641, 640 }, { 0, 662, 660 } };
			check( "taps", timed( run( { { 646, 646 }, { 648, 648 }, { 650, 650 } }, steady, { } ) ),
			       { 647, 649, 651 } );
			check( "two taps", timed( run( { { 646, 646 }, { 648, 649 } }, steady, { 647 } ) ), { 646, 649, 650 } );

			// held, the gun fires again for a second portal (Lasers' orange 670).
			check( "held",
			       timed( run( { { 645, 658 } }, { { 0, 641, 640 }, { 0, 648, 647 }, { 0, 662, 660 } }, { 656 } ) ),
			       { 645, 655, 656, 657, 658, 659 } );

			// two portals in one gap of a stalled connection: each press its own.
			check( "stall",
			       timed( run( { { 645, 645 }, { 668, 668 } }, { { 0, 640, 640 }, { 0, 690, 684 } }, { 662, 686 } ) ),
			       { 661, 685 } );

			// a key down in the first command isn't a press to move.
			check( "down before", timed( run( { { 600, 604 } }, { { 0, 599, 590 }, { 0, 640, 620 } }, { } ) ),
			       { 600, 601, 602, 603, 604 } );

			// what a use is of can be in a later command (Catapult Catch's orange at
			// 565), and comes on its own tick: as far between the packets, else the
			// tick before the host's demo has the button down.
			replay_demo_t use                     = run( { { 650, 652 } }, late, { }, button_use );
			use.m_commands[ 52 ].m_command.m_used = 20;
			const auto uses = [ & ]( const char* what, replay_demo_t demo, const ticks_t& wanted, std::int32_t named ) {
				check( what, timed( demo ), wanted );
				time_presses( demo, { } );

				for( const demos::demo_usercmd_t& command : demo.m_commands )
					good = good && ( command.m_command.m_used == 20 ) == ( command.m_tick == named );
			};

			use.m_packets = steady;
			uses( "use", use, { 651, 652, 653 }, 653 );
			demos::press_change_t button{ };
			button.m_tick   = 651;
			button.m_entity = 20;
			button.m_kind   = demos::press_kind_t::use;
			button.m_down   = true;
			take_presses( use, { button } );
			partner_outcome_t pressed{ };
			pressed.m_kind   = outcome_kind_t::use;
			pressed.m_tick   = 651;
			pressed.m_entity = 20;
			use.m_outcomes   = { pressed };

			// the press is nearer: the name can come after the use (Tbeam Drill's blue at 782).
			uses( "use of a button", use, { 650, 651, 652 }, 652 );
			replay_demo_t held              = use;
			held.m_host_presses[ 0 ].m_tick = 654;
			held.m_outcomes[ 0 ].m_tick     = 654;
			uses( "use while held", held, { 651, 652, 653 }, 653 );
			use.m_commands[ 50 ].m_command.m_used = 20;
			use.m_commands[ 52 ].m_command.m_used = 0;
			uses( "use on the press", use, { 650, 651, 652 }, 650 );

			// a button the guest saw go down on its packet's tick.
			demos::press_change_t seen = button;
			seen.m_tick                = 662;
			use.m_presses              = { seen };
			take_presses( use, { button } );
			good = good && use.m_presses[ 0 ].m_tick == 651;

			// pressed again right after what the first press uses came.
			replay_demo_t again                     = run( { { 650, 652 }, { 654, 655 } }, steady, { }, button_use );
			again.m_commands[ 52 ].m_command.m_used = 20;
			take_presses( again, { button } );
			again.m_host_presses[ 0 ].m_tick = pressed.m_tick = 655;
			again.m_outcomes                                  = { pressed };
			uses( "use, then a press", again, { 651, 652, 653, 654, 656 }, 654 );

			// a button that no command names, in the packets of one that is named.
			replay_demo_t other                     = run( { { 649, 649 }, { 652, 652 } }, steady, { }, button_use );
			other.m_commands[ 49 ].m_command.m_used = 20;
			demos::press_change_t unnamed           = button;
			unnamed.m_tick                          = 655;
			unnamed.m_entity                        = 45;
			take_presses( other, { button, unnamed } );
			pressed.m_tick          = 651;
			partner_outcome_t apart = pressed;
			apart.m_tick            = 655;
			apart.m_entity          = 45;
			other.m_outcomes        = { pressed, apart };
			uses( "use of two", other, { 650, 654 }, 650 );

			// a lever.
			replay_demo_t lever                     = run( { { 650, 650 } }, steady, { }, button_use );
			lever.m_commands[ 50 ].m_command.m_used = 20;
			demos::gate_t moved{ };
			moved.m_kind   = demos::gate_kind_t::mover;
			moved.m_open   = 654;
			moved.m_entity = 20;
			moved.m_seen   = demos::seen_by_blue;
			lever.m_gates  = { moved };
			uses( "lever", lever, { 653 }, 653 );

			// a cube picked up and dropped, which no command names.
			replay_demo_t  cube = run( { { 648, 649 }, { 656, 656 } }, steady, { }, button_use );
			demos::taken_t taken{ };
			taken.m_entity    = 20;
			taken.m_tick      = 648;
			taken.m_dropped   = 660;
			cube.m_host_taken = { taken };
			uses( "cube", cube, { 647, 648, 659 }, -1 );

			// picked up without a press just before the press that drops it (Industrial Fan's orange at 1469).
			replay_demo_t drop                     = run( { { 656, 656 } }, steady, { }, button_use );
			drop.m_commands[ 56 ].m_command.m_used = 20;
			drop.m_host_taken                      = { taken };
			drop.m_host_taken[ 0 ].m_tick          = 652;
			drop.m_host_taken[ 0 ].m_dropped       = 658;
			uses( "drop", drop, { 657 }, 657 );

			// a guest's use on a tick of its own after the packet that already had it.
			replay_demo_t ahead = run( { { 650, 650 } }, { { 0, 645, 640 }, { 0, 649, 655 } }, { }, button_use );
			ahead.m_presses     = { button };
			ahead.m_presses[ 0 ].m_tick     = 648;
			ahead.m_presses[ 0 ].m_position = { 50.0f, 0.0f, eye_height };
			ahead.m_run_start               = 600;
			std::vector< partner_outcome_t > made;
			outcomes_from( ahead, nullptr, made );

			if( made.size( ) != 1 || made[ 0 ].m_tick != 648 ) {
				good = false;
				std::printf( "    press ticks: ahead: %zu outcomes\n", made.size( ) );
			}

			if( !good )
				std::printf( "    press ticks: failed\n" );

			return good;
		}

		// what a dropper lets fall: which of the run's objects fell by themselves,
		// and ours on the same way from the tick it starts to fall.
		bool test_falls( ) {
			using namespace recorded_partner;
			using places_t    = std::vector< demos::object_place_t >;
			const auto placed = []( std::int32_t entity, std::int32_t tick, float x, float z ) {
				return demos::object_place_t{ entity,
				                              demos::object_event_t::moved,
				                              { tick, { x, 0.0f, z }, { }, { 0.0f, 90.0f, 0.0f }, 0, 0, tick } };
			};

			const auto event = []( std::int32_t entity, std::int32_t tick, demos::object_event_t what ) {
				return demos::object_place_t{ entity, what, { tick, { }, { }, { }, 0, 0, tick } };
			};

			// a cube seen where it lies, then falling from 650 on with its landing off
			// to the side, and still from 680 on: each demo has every other place.
			places_t   own{ placed( 20, 600, 0.0f, 500.0f ) }, others;
			const auto height = []( std::int32_t into ) {
				return std::max( 500.0f - static_cast< float >( into * into ) / 6.0f, 350.0f );
			};

			for( std::int32_t into = 0; into <= 30; ++into )
				( into % 2 == 0 ? own : others )
				    .push_back( placed( 20, 650 + into, static_cast< float >( into ), height( into ) ) );

			own.push_back( placed( 20, 681, 30.0f, height( 30 ) ) );

			// thrown by a player from 700 on; and fallen in one's hands, and too little.
			own.push_back( event( 20, 690, demos::object_event_t::held ) );
			own.push_back( event( 20, 700, demos::object_event_t::dropped ) );

			for( std::int32_t into = 1; into <= 30; ++into )
				own.push_back( placed( 20, 700 + into, 0.0f, height( into ) ) );

			own.push_back( placed( 21, 731, 0.0f, 500.0f ) );
			own.push_back( placed( 21, 733, 0.0f, 450.0f ) );
			std::vector< partner_fall_t > falls;
			falls_from( own, others, falls );

			const bool found = falls.size( ) == 1 && falls[ 0 ].m_entity == 20 && falls[ 0 ].m_lay &&
			                   falls[ 0 ].m_path.size( ) == 30 && falls[ 0 ].m_path.front( ).m_tick == 651 &&
			                   falls[ 0 ].m_path.back( ).m_tick == 680;
			if( !found ) {
				std::printf( "    falls: %zu, the first of %zu places\n", falls.size( ),
				             falls.empty( ) ? 0 : falls[ 0 ].m_path.size( ) );

				return false;
			}

			// one that went out of sight as it fell (into a portal) was as fast there.
			own.resize( 13 );
			others.resize( 11 );
			std::vector< partner_fall_t > lost;
			falls_from( own, others, lost );

			if( lost.size( ) != 1 || falls[ 0 ].m_path.back( ).m_velocity.m_z != 0.0f ||
			    lost[ 0 ].m_path.back( ).m_velocity.m_z > -300.0f ) {
				std::printf( "    falls: %zu lost, %.0f at its end\n", lost.size( ),
				             lost.empty( ) ? 0.0 : static_cast< double >( lost[ 0 ].m_path.back( ).m_velocity.m_z ) );

				return false;
			}

			// ours is on the way at its height, as fast, near it.
			const vector_t at{ 10.0f, 5.0f, height( 12 ) };
			const bool matched = fall_tick( falls[ 0 ], at, 4.0f ) == 662 && fall_tick( falls[ 0 ], at, 0.5f ) == -1 &&
			                     fall_tick( falls[ 0 ], { 70.0f, 0.0f, at.m_z }, 4.0f ) == -1 &&
			                     fall_tick( falls[ 0 ], { 0.0f, 0.0f, 510.0f }, 1.0f ) == -1 &&
			                     fall_tick( falls[ 0 ], { 0.0f, 0.0f, 100.0f }, 1.0f ) == -1;

			// ours lies 9 units off and falls straight down 20 ticks later than the
			// run's: it eases onto that one's way, as long after it left its place;
			// 10 ticks later it is where the run's was by then. one made in the air
			// goes on from its height; in a hand it stays there.
			const auto played = [ & ]( std::int32_t first, std::int32_t taken, const player_state_t& runner,
			                           bool lay = true, std::int32_t start = 1000 ) {
				replay_demo_t demo = walking_run( );
				demo.m_falls       = falls;

				if( start == starts_later )
					demo.m_run_start = 1080;

				for( partner_fall_t& fall : demo.m_falls ) {
					for( demos::demo_moment_t& place : fall.m_path )
						place.m_tick += start == starts_later ? 400 : 0;
				}

				hold_rig_t rig( demo, true );
				rig.m_runner = runner;
				const server_entity_t cube{ "prop_weighted_cube", { 9.0f, 0.0f, 500.0f }, { }, {} };

				if( lay )
					rig.m_entities[ 9 ] = cube;

				rig.m_replay.start( start );
				std::vector< vector_t > way;

				for( std::int32_t tick = 1001; tick <= first + 25; ++tick ) {
					if( tick == first && !lay )
						rig.m_entities[ 9 ] = cube;

					if( tick >= first && way.size( ) < ( lay ? 3U : 8U ) )
						rig.m_entities[ 9 ].m_position.m_z = height( static_cast< std::int32_t >( way.size( ) ) );

					if( tick == taken )
						rig.set( 2, "m_hAttachedObject", 9 );

					rig.follow( tick, tick );

					if( tick >= first )
						way.push_back( rig.m_entities[ 9 ].m_position );
				}

				return way;
			};

			// from a tick on it is that many further along the run's way, never having jumped.
			const auto runs = [ & ]( const std::vector< vector_t >& way, std::int32_t further,
			                         std::size_t eased = 17 ) {
				bool same{ true };

				for( std::size_t into = 3; into < way.size( ); ++into ) {
					const std::int32_t tick = std::min( static_cast< std::int32_t >( into ) + further, 30 );
					same                    = same && way[ into ].m_x - way[ into - 1 ].m_x < 2.0f &&
					       way[ into - 1 ].m_z - way[ into ].m_z < 20.0f &&
					       ( into < eased || tick == 30 ||
					         apart( way[ into ], { static_cast< float >( tick ), 0.0f, height( tick ) } ) < 0.1f );
				}

				return same;
			};

			const std::vector< vector_t > way = played( 1070, -1, { } ), held = played( 1070, 1085, { } );
			const bool                    same = runs( way, 0 ) && runs( played( 1060, -1, { } ), 10 ) &&
			                  runs( played( 1070, -1, { }, false ), 0, 22 ) &&
			                  runs( played( 1050, -1, { }, true, starts_later ), 0 );  // over the run's start at 1080
			player_state_t under{ };
			under.m_known        = true;
			under.m_position     = { 15.0f, 0.0f, 340.0f };
			const vector_t met   = played( 1070, -1, under ).back( );
			const bool     early = played( 1020, -1, { }, true, starts_later ).back( ).m_x ==
			                   9.0f;  // before the start, and not at the run's time
			const bool left_alone = early && apart( held.back( ), held[ 15 ] ) == 0.0f &&
			                        apart( held[ 14 ], way[ 14 ] ) == 0.0f && met.m_z > 340.0f + player_height;

			// of two down one shaft the nearer in time, though it was first seen further
			// down than the other and slower there; and a savestate from before the fall
			// has ours where it lay.
			replay_demo_t  shaft    = walking_run( );
			partner_fall_t near_one = falls[ 0 ], far_one = falls[ 0 ];
			near_one.m_lay = far_one.m_lay = false;
			near_one.m_path.clear( );

			for( std::int32_t into = 0; into <= 20; ++into )
				near_one.m_path.push_back(
				    placed( 20, 659 + into, 8.0f, 489.0f - static_cast< float >( into * into ) / 6.0f ).m_place );

			far_one.m_path.erase( far_one.m_path.begin( ), far_one.m_path.begin( ) + 2 );

			for( demos::demo_moment_t& place : far_one.m_path )
				place.m_tick += 100;

			shaft.m_falls = { near_one, far_one };
			hold_rig_t rig( shaft, true );
			rig.m_entities[ 9 ] = server_entity_t{ "prop_weighted_cube", { 0.0f, 0.0f, 500.0f }, { }, {} };
			clock_save_t before{ };
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1050 );
			rig.m_replay.save_clock( before );
			const auto went = [ & ]( std::size_t which ) { return rig.m_replay.demo( ).m_falls[ which ].m_ours == 9; };
			bool       far_taken{ };

			for( std::int32_t into = 0; into <= 15; ++into ) {
				if( !went( 0 ) && !far_taken )
					rig.m_entities[ 9 ].m_position.m_z = height( into );

				rig.follow( 1050 + into, 1050 + into );
				far_taken = far_taken || went( 1 );
			}

			const bool     nearer          = went( 0 ) && !far_taken;
			const vector_t rest            = { 0.0f, 0.0f, 500.0f };
			rig.m_entities[ 9 ].m_position = rest;
			rig.m_replay.load_clock( before );
			rig.follow( 1051, 1060 );

			const bool loaded = !went( 0 ) && !went( 1 ) && apart( rig.m_entities[ 9 ].m_position, rest ) == 0.0f;
			if( !( matched && same && left_alone && nearer && loaded ) )
				std::printf( "    falls: matched %d same %d left alone %d nearer %d loaded %d\n", matched, same,
				             left_alone, nearer, loaded );

			return matched && same && left_alone && nearer && loaded;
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
			const bool     judged = going_into( falling, floor ) && !going_into( rising, floor ) &&
			                    !going_into( far, floor ) && going_into( doors, doors_portal ) &&
			                    !going_into( player_state_t{ }, floor );

			// a run with orange's portal 2 shot at its 650 (a tick's press),
			// the run's portal landing at landing (-1 none heard) and its player
			// going through it at needed.
			const auto shot_run = []( std::int32_t landing, std::int32_t needed = -1 ) {
				replay_demo_t demo = walking_run( );
				demo.m_commands[ 50 ].m_command.m_buttons |= button_attack2;

				if( landing >= 0 ) {
					partner_outcome_t portal{ };
					portal.m_tick   = landing;
					portal.m_kind   = outcome_kind_t::portal;
					portal.m_entity = -1;
					portal.m_portal = 2;
					portal.m_needed = needed;
					demo.m_outcomes.push_back( portal );
				}

				return demo;
			};

			// the run's portal knows the tick its shot was made on.
			bool       marked = true;
			const auto played = [ & ]( const player_state_t& other, bool placed, std::int32_t through,
			                           std::vector< std::int32_t >& fired, std::int32_t landing = -1,
			                           std::int32_t needed = -1, bool exact = false ) {
				hold_rig_t rig( shot_run( landing, needed ) );
				rig.m_replay.set_exact( exact );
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
					if( ( made.m_buttons & button_attack2 ) != 0 && ( again.m_buttons & button_attack2 ) != 0 &&
					    made.m_angles.m_y == 50.0f )
						fired.push_back( tick );
				}

				marked = marked && ( landing < 0 || ( !fired.empty( ) && rig.m_replay.demo( ).m_outcomes[ 0 ].m_shot ==
				                                                             rig.m_replay.run_tick( fired[ 0 ] ) ) );
			};

			// going into the portal that stays (portal 1): out of the new one,
			// which lands no earlier than the run's (Infinifling's 761), and
			// fires at once when the run's lands on the next tick (Lasers').
			player_state_t staying = falling;
			staying.m_position     = { 500.0f, 0.0f, 40.0f };
			std::vector< std::int32_t > through, capped, clear, unplaced, stays, lands, next, needed, at_once, on_run;
			played( falling, true, 1052, through );
			played( falling, true, 1100, capped );
			played( far, true, 1100, clear );
			played( falling, false, 1100, unplaced );
			played( staying, true, 1100, stays );
			played( staying, true, 1100, lands, 653 );
			played( staying, true, 1100, next, 651 );

			// its own step through the portal ends the wait (Funnel Catch's 713).
			played( falling, true, 1100, needed, 651, 654 );
			played( falling, true, 1100, at_once, 651, 653 );

			// Exact waits for nobody.
			played( falling, true, 1100, on_run, 651, -1, true );
			const bool waited =
			    through == std::vector< std::int32_t >{ 1052 } &&
			    capped == std::vector< std::int32_t >{ 1050 + shot_wait_most } &&
			    clear == std::vector< std::int32_t >{ 1050 } && unplaced == std::vector< std::int32_t >{ 1050 } &&
			    stays == std::vector< std::int32_t >{ 1050 } && lands == std::vector< std::int32_t >{ 1052 } &&
			    next == std::vector< std::int32_t >{ 1050 } && needed == std::vector< std::int32_t >{ 1051 } &&
			    at_once == std::vector< std::int32_t >{ 1050 } && on_run == std::vector< std::int32_t >{ 1050 } &&
			    marked;

			if( !( judged && waited ) )
				std::printf( "    shot waits: judged %d, fired at %d %d %d %d %d %d %d\n", judged,
				             through.empty( ) ? -1 : through[ 0 ], capped.empty( ) ? -1 : capped[ 0 ],
				             clear.empty( ) ? -1 : clear[ 0 ], unplaced.empty( ) ? -1 : unplaced[ 0 ],
				             stays.empty( ) ? -1 : stays[ 0 ], lands.empty( ) ? -1 : lands[ 0 ],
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
			const bool           started = flight_start( demo, ball, start, velocity ) && start.m_tick == 630 &&
			                     std::fabs( velocity.m_x ) < 0.5f && std::fabs( velocity.m_y + 600.0f ) < 0.5f &&
			                     std::fabs( velocity.m_z ) < 0.5f;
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
				sources.m_set_source = []( void*, std::int32_t, command_source_fn_t, void* ) { return true; };
				sources.m_teleport   = []( void*, std::int32_t, const vector_t*, const vector_t*, const vector_t* ) {
                    return true;
				};

				sources.m_place  = []( void*, std::int32_t, const vector_t&, const vector_t& ) { return true; };
				sources.m_entity = []( void* context, std::int32_t index, server_entity_t& entity ) {
					if( index != 50 )
						return false;

					entity            = { };
					entity.m_class    = "prop_weighted_cube";
					entity.m_name     = "Ball_Fake";
					entity.m_position = static_cast< flight_world_t* >( context )->m_ball;

					return true;
				};

				sources.m_move = []( void* context, std::int32_t index, const vector_t* position, const vector_t*,
				                     const vector_t* moved ) {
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
					replay.follow( at, partner );

					if( world.m_moves != moves && world.m_moved_at < 0 )
						world.m_moved_at = replay.player_tick( at );
				}
			};

			flight_world_t waiting;
			play( { -768.0f, -181.0f, 37.0f }, waiting );
			const bool flown = waiting.m_moves == 1 && waiting.m_moved_at == 630 &&
			                   std::fabs( waiting.m_ball.m_y - 600.0f ) < 0.5f &&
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

				const auto caught = std::find_if(
				    run.m_held.begin( ), run.m_held.end( ),
				    []( const partner_held_t& one ) { return one.m_from >= 1715 && one.m_from <= 1730; } );

				runs = runs && caught != run.m_held.end( ) && std::strcmp( caught->m_name, "ball_fake" ) == 0 &&
				       flight_start( run, *caught, start, velocity ) && start.m_tick < caught->m_from;
				if( runs )
					std::printf( "    ball flight: ball_fake caught at %d flies from run tick %d at %.0f %.0f %.0f\n",
					             caught->m_from, start.m_tick, static_cast< double >( start.m_position.m_x ),
					             static_cast< double >( start.m_position.m_y ),
					             static_cast< double >( start.m_position.m_z ) );
			}
			else
				std::printf( "    ball flight: the WR run skipped (P2SR_TEST_DEMOS has no board demos)\n" );

			const bool all = started && needs_name && flown && left_alone && runs;
			if( !all )
				std::printf( "    ball flight: started %d named %d flown %d (%d moves at %d) left alone %d runs %d\n",
				             started, needs_name, flown, waiting.m_moves, waiting.m_moved_at, left_alone, runs );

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
			const bool paired = pairs.size( ) == 1 && std::strcmp( pairs[ 0 ].m_own.m_name, "lever_a-knob" ) == 0 &&
			                    std::strcmp( pairs[ 0 ].m_other.m_name, "lever_b-knob" ) == 0 &&
			                    pairs[ 0 ].m_use == 640 && pairs[ 0 ].m_theirs;
			std::string command;
			const bool  line = press_command( "lever_a-knob", command ) &&
			                  command == R"(cmd1 script {EntFire("lever_a-knob","Open","",0,null)})" &&
			                  !press_command( "a\"b", command );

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

			const auto play = [ & ]( std::int32_t other_at, bool own_moves, lever_world_t& world, bool held = false,
			                         const replay_demo_t* run = nullptr ) {
				world.m_other_at = other_at;
				replay_sources_t sources{ };
				sources.m_context    = &world;
				sources.m_set_source = []( void*, std::int32_t, command_source_fn_t, void* ) { return true; };
				sources.m_teleport   = []( void*, std::int32_t, const vector_t*, const vector_t*, const vector_t* ) {
                    return true;
				};

				sources.m_place  = []( void*, std::int32_t, const vector_t&, const vector_t& ) { return true; };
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
					replay.hold( 645, 10 );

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
					replay.follow( at, partner );
					world.m_last = std::max( world.m_last, world.m_now );
				}
			};

			lever_world_t in_step;
			play( 650, true, in_step );
			lever_world_t stuck;
			play( 650, false, stuck );
			lever_world_t late;
			play( 680, true, late );

			// standing at 645, the track stops; it is pressed again all the
			// same, its track stopped there.
			lever_world_t waiting;
			play( 650, false, waiting, true );

			// with no press of its own (the other robot's levers), none.
			replay_demo_t unpressed = demo;
			for( demos::demo_usercmd_t& recorded : unpressed.m_commands )
				recorded.m_command.m_buttons &= ~button_use;

			lever_world_t watched;
			play( 650, true, watched, true, &unpressed );
			const bool played = in_step.m_presses.empty( ) && stuck.m_presses.size( ) == 1 &&
			                    stuck.m_presses[ 0 ] == 647 && late.m_presses.size( ) == 1 &&
			                    late.m_presses[ 0 ] >= 680 && late.m_presses[ 0 ] <= 682 &&
			                    waiting.m_presses.size( ) == 1 && waiting.m_presses[ 0 ] >= 645 &&
			                    waiting.m_presses[ 0 ] <= 646 && watched.m_presses.empty( ) && watched.m_last >= 680;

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

				constexpr run_t runs_of[]{
				    { "184544", "184545", 1 }, { "184545", "184544", 0 }, { "111780", "111781", 1 },
				    { "111781", "111780", 0 }, { "67591", "67590", 1 },   { "67590", "67591", 0 },
				    { "156179", "156180", 1 }, { "156180", "156179", 0 }, { "131850", "131849", 1 },
				    { "131849", "131850", 0 }, { "160257", "160256", 1 }, { "160256", "160257", 0 },
				    { "95164", "95163", 1 },   { "95163", "95164", 0 },   { "124194", "124195", 1 },
				    { "124195", "124194", 0 }, { "129453", "129454", 1 }, { "129454", "129453", 0 },
				    { "85067", "85066", 1 },   { "85066", "85067", 0 } };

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
						right = pairs.size( ) == 2 &&
						        std::strcmp( pairs[ 0 ].m_own.m_name, "lever_2b-push_button_knob" ) == 0 &&
						        std::strcmp( pairs[ 0 ].m_other.m_name, "lever_2a-push_button_knob" ) == 0 &&
						        pairs[ 0 ].m_use == 1992 && !pairs[ 0 ].m_theirs &&
						        std::strcmp( pairs[ 1 ].m_own.m_name, "lever_2a-push_button_knob" ) == 0 &&
						        pairs[ 1 ].m_use == 2002 && !pairs[ 1 ].m_theirs;

					for( const press_pair_t& pair : pairs )
						std::printf(
						    "    press together: %s presses %s at %d (open %d to %d) with %s (open %d to %d)\n",
						    one.m_one, pair.m_own.m_name, pair.m_use, pair.m_own.m_open, pair.m_own.m_close,
						    pair.m_other.m_name, pair.m_other.m_open, pair.m_other.m_close );

					if( !right ) {
						std::printf( "    press together: %s has %zu pairs\n", one.m_one, pairs.size( ) );
						runs = false;
					}
				}
			}
			else
				std::printf( "    press together: the WR runs skipped (P2SR_TEST_DEMOS has no board demos)\n" );

			const bool all = paired && line && played && runs;
			if( !all )
				std::printf( "    press together: paired %d line %d played %d (%zu, %zu at %d, %zu at %d) runs %d\n",
				             paired, line, played, in_step.m_presses.size( ), stuck.m_presses.size( ),
				             stuck.m_presses.empty( ) ? -1 : stuck.m_presses[ 0 ], late.m_presses.size( ),
				             late.m_presses.empty( ) ? -1 : late.m_presses[ 0 ], runs );

			if( !all )
				std::printf( "    press together: waiting %zu at %d, watched to %d\n", waiting.m_presses.size( ),
				             waiting.m_presses.empty( ) ? -1 : waiting.m_presses[ 0 ], watched.m_last );

			return all;
		}

		// #1464: a player's portal does the run's portal's job when it is on
		// its surface and over it, wherever the player's aim put it there.
		bool test_portal_serves( ) {
			using namespace recorded_partner;

			// Flings: the wall the partner walks into (blue portal 2, facing
			// +x), and a player's shot 60 units along it (#1464's report).
			gate_t wall       = named( "blue portal 2", gate_kind_t::portal );
			wall.m_portal     = 2;
			wall.m_position   = { -64.0f, -155.1f, 184.0f };
			const bool along  = serves( wall, { -64.0f, -95.0f, 184.0f } );
			const bool beside = !serves( wall, { -64.0f, -219.2f, 184.0f } ) &&
			                    !serves( wall, { -20.0f, -155.1f, 184.0f } );
			const bool above = serves( wall, { -64.0f, -155.1f, 290.0f } ) &&
			                   !serves( wall, { -64.0f, -155.1f, 296.1f } );

			// Lasers: blue's first portal 2 (603), 108 units along the wall
			// from the one the partner goes through (777), isn't it (#965).
			gate_t lasers     = wall;
			lasers.m_position = { -921.0f, -256.0f, -520.0f };
			lasers.m_angles   = { 0.0f, 90.0f, 0.0f };
			const bool first  = !serves( lasers, { -1029.0f, -256.0f, -520.0f } ) &&
			                   serves( lasers, { -960.0f, -256.0f, -520.0f } );

			// a floor portal (Flings' orange portal 1): on the floor over it,
			// not on the wall beside it.
			gate_t floor     = wall;
			floor.m_position = { 704.0f, 1056.0f, 18.0f };
			floor.m_angles   = { 270.0f, 97.9f, 0.0f };

			const bool flat = serves( floor, { 650.0f, 1100.0f, 18.5f } ) &&
			                  !serves( floor, { 704.0f, 1056.0f, 74.0f } );
			if( !( along && beside && above && first && flat ) )
				std::printf( "    portal serves: along %d beside %d above %d first %d flat %d\n", along, beside, above,
				             first, flat );

			return along && beside && above && first && flat;
		}

		// ---- the adaptive clock (#1497) ------------------------------------------------

		// a link of the walking run blocking at block, made and used there, its
		// gate a door at entity 5.
		// a gate link's is a fizzler: a door the body asks for itself.
		recorded_partner::link_t link_at( recorded_partner::link_kind_t kind, recorded_partner::link_side_t side,
		                                  std::int32_t block = 650 ) {
			recorded_partner::link_t link{ };
			link.m_kind        = kind;
			link.m_side        = side;
			link.m_made        = block;
			link.m_used        = block;
			link.m_block       = block;
			link.m_loiter      = block;
			link.m_reach       = -1.0f;
			gate_t& door       = link.m_gates[ 0 ];
			door               = named( "door", gate_kind_t::fizzler );
			door.m_entity      = 5;
			door.m_prop        = gate_prop_t::sequence;
			door.m_values[ 0 ] = 1;
			door.m_value_count = 1;
			link.m_gates[ 1 ]  = named( "", gate_kind_t::door );

			return link;
		}

		recorded_partner::replay_demo_t linked_run( std::vector< recorded_partner::link_t > links ) {
			recorded_partner::replay_demo_t demo = walking_run( );
			demo.m_links                         = std::move( links );

			return demo;
		}

		// the rig's game: the door at 5 (m_nSequence: value), the runner far
		// from everything.
		void door_world( hold_rig_t& rig, std::int64_t value ) {
			rig.m_entities[ 5 ]         = { };
			rig.m_entities[ 5 ].m_class = "prop_testchamber_door";
			rig.m_entities[ 5 ].m_name  = "door";
			rig.m_field                 = "m_nSequence";
			rig.m_value                 = value;
			rig.m_runner.m_known        = true;
			rig.m_runner.m_position     = { 1000.0f, 1000.0f, 1000.0f };
		}

		// the track on the recording's time from our 1000 up to last.
		bool on_time( hold_rig_t& rig, std::int32_t first, std::int32_t last ) {
			bool on = true;

			for( std::int32_t tick = first; tick <= last; ++tick ) {
				rig.follow( tick, tick );
				on = on && rig.m_replay.track( ) == 600.0 + ( tick - 1000 );
			}

			return on;
		}

		// a runner on the recording's time: the track is the old run tick on
		// every server tick, the link free before it gets there, freed
		// partway through its loitering (630 to 650) and that loitering
		// played, not skipped.
		bool test_clock_on_time( ) {
			using namespace recorded_partner;
			link_t door   = link_at( link_kind_t::gate, link_side_t::wait );
			door.m_loiter = 630;
			hold_rig_t rig( linked_run( { door } ) );
			door_world( rig, 1 );
			const bool started = rig.m_replay.start( 1000 );

			const bool on = on_time( rig, 1000, 1090 ) && rig.m_replay.waited( ) == 0 &&
			                rig.m_replay.link_states( )[ 0 ].m_free;
			if( !( started && on ) )
				std::printf( "    clock on time: started %d on %d (%.2f)\n", started, on, rig.m_replay.track( ) );

			return started && on;
		}

		// an unfree link (AT9): full speed up to its block and standing on
		// it, never past; it goes on m_lag after its check first passes, at
		// full speed on that tick, and a check that stops passing starts over.
		bool test_clock_unfree( ) {
			using namespace recorded_partner;
			link_t door = link_at( link_kind_t::gate, link_side_t::wait );
			door.m_lag  = 5;
			hold_rig_t rig( linked_run( { door } ) );
			door_world( rig, 0 );
			rig.m_replay.start( 1000 );
			bool full = true, still = true;

			for( std::int32_t tick = 1000; tick <= 1150; ++tick ) {
				rig.follow( tick, tick );
				const double now = rig.m_replay.track( );
				full             = full && ( tick > 1050 || now == 600.0 + ( tick - 1000 ) );
				still            = still && ( tick < 1050 || now == 650.0 );
			}

			const bool stands = full && still && rig.m_replay.track( ) == 650.0 && rig.m_replay.blocked_link( ) == 0 &&
			                    rig.m_replay.waited( ) > 0;
			rig.m_value = 1;
			rig.follow( 1151, 1155 );
			const bool lagging = rig.m_replay.track( ) == 650.0;
			rig.follow( 1156, 1156 );
			const bool goes = rig.m_replay.track( ) == 651.0 && rig.m_replay.link_states( )[ 0 ].m_free &&
			                  rig.m_replay.link_states( )[ 0 ].m_blocked > 0;

			hold_rig_t again( linked_run( { door } ) );
			door_world( again, 0 );
			again.m_replay.start( 1000 );
			again.follow( 1000, 1150 );
			again.m_value = 1;
			again.follow( 1151, 1153 );
			again.m_value = 0;
			again.follow( 1154, 1154 );
			const bool reset = again.m_replay.link_states( )[ 0 ].m_since < 0;
			again.m_value    = 1;
			again.follow( 1155, 1159 );
			const bool over = reset && again.m_replay.track( ) == 650.0;
			again.follow( 1160, 1160 );

			const bool after = over && again.m_replay.track( ) == 651.0;
			if( !( stands && lagging && goes && after ) )
				std::printf(
				    "    clock unfree: stands %d (full %d still %d %.2f) lagging %d goes %d after %d (%d %.2f)\n",
				    stands, full, still, rig.m_replay.track( ), lagging, goes, after, reset, again.m_replay.track( ) );

			return stands && lagging && goes && after;
		}

		void portal_world( hold_rig_t& rig, const vector_t& one, const vector_t& two, bool placed );

		// #1516: a gate wait is watched from its p, and one whose check holds
		// and is old enough by the time the track gets there doesn't slow it.
		bool test_clock_aging( ) {
			using namespace recorded_partner;
			link_t door = link_at( link_kind_t::gate, link_side_t::wait );
			door.m_made = 610;
			door.m_lag  = 40;
			hold_rig_t rig( linked_run( { door } ) );
			door_world( rig, 1 );
			rig.m_replay.start( 1000 );
			const bool on = on_time( rig, 1000, 1060 ) && rig.m_replay.link_states( )[ 0 ].m_free &&
			                rig.m_replay.waited( ) == 0;

			if( !on )
				std::printf( "    clock aging: %.2f since %d\n", rig.m_replay.track( ),
				             rig.m_replay.link_states( )[ 0 ].m_since );

			return on;
		}

		// where the runner is in the gate the partner keeps open (tie_at).
		constexpr vector_t tie_gate{ 300.0f, 0.0f, 0.0f };

		// a keep: the partner stands at b for the runner's touch of what it made.
		recorded_partner::tie_t tie_at( recorded_partner::thing_kind_t kind, std::int32_t b, std::int32_t made ) {
			using namespace recorded_partner;
			tie_t tie{ };
			tie.m_kind               = tie_kind_t::keep;
			tie.m_block              = b;
			tie.m_end                = b + 1;
			tie.m_takeoff            = -1;
			tie.m_landing            = -1;
			tie.m_uses               = kind == thing_kind_t::portals ? 1 : 0;
			tie.m_touch.m_kind       = kind;
			tie.m_touch.m_made       = made;
			tie.m_touch.m_first      = made + 1;
			tie.m_touch.m_last       = made + 2;
			tie.m_touch.m_end        = b + 1;
			tie.m_touch.m_entity     = 7;
			tie.m_touch.m_volume     = { true, { 290.0f, -10.0f, 0.0f }, { 310.0f, 10.0f, 100.0f }, tie_gate };
			tie.m_touch.m_gates[ 0 ] = named( "orange portal 1", gate_kind_t::portal );
			tie.m_touch.m_gates[ 1 ] = named( "orange portal 2", gate_kind_t::portal );

			// the partner's pair where portal_world has it.
			tie.m_touch.m_gates[ 0 ].m_position = { 0.0f, 500.0f, 0.0f };
			tie.m_touch.m_gates[ 1 ].m_position = { 1000.0f, 500.0f, 0.0f };

			return tie;
		}

		// a walk on the ground with ties.
		recorded_partner::replay_demo_t tied_run( std::vector< recorded_partner::tie_t > ties ) {
			recorded_partner::replay_demo_t demo = walking_run( );
			demo.m_on_ground.assign( 700, true );
			demo.m_ties = std::move( ties );

			return demo;
		}

		// a walk with a jump at 650, in the air to 679, its shot at 655.
		recorded_partner::replay_demo_t jumping_run( ) {
			recorded_partner::replay_demo_t demo = walking_run( );
			demo.m_on_ground.assign( 700, true );

			for( std::size_t tick = 651; tick < 680; ++tick )
				demo.m_on_ground[ tick ] = false;

			demo.m_flights.push_back( { 650, 680, 0, 0 } );

			for( demos::demo_usercmd_t& command : demo.m_commands )
				command.m_command.m_buttons = command.m_tick == 655 ? button_attack : 0u;

			return demo;
		}

		// the jumping run in a game with a light bridge in its way in the air:
		// followed to our 1060, released there at 660, before the step it can't take.
		std::unique_ptr< hold_rig_t > released( ) {
			auto rig                     = std::make_unique< hold_rig_t >( jumping_run( ) );
			rig->m_entities[ 9 ].m_class = "projected_wall_entity";
			rig->m_runner.m_known        = true;
			rig->m_runner.m_position     = { 1000.0f, 1000.0f, 1000.0f };
			rig->m_replay.start( 1000 );
			rig->follow( 1000, 1059 );
			rig->m_in_way = 9;
			rig->follow( 1060, 1060 );
			rig->m_in_way = -1;

			return rig;
		}

		// a step it can't take in the air: from that tick the game moves it, with
		// the view it had, crouched, and it stays where that leaves it.
		bool test_clock_falls( ) {
			using namespace recorded_partner;
			const auto          rig    = released( );
			Replay&             replay = rig->m_replay;
			const std::uint32_t placed = rig->m_placements;
			bool                falls  = placed == 60;
			rig->m_loose.m_position    = { 60.0f, 0.0f, 0.0f };

			for( std::int32_t tick = 1061; tick <= 1500; ++tick ) {
				rig->m_loose.m_grounded = tick > 1100;
				if( !rig->m_loose.m_grounded )
					rig->m_loose.m_position.m_z -= 70.0f;

				rig->follow( tick, tick );
				const player_command_t made = rig->command( tick + 1 );
				falls = falls && replay.fell( ) == body_reason_t::bridge && replay.stand( ) == body_reason_t::bridge &&
				        replay.track( ) == 660.0 && rig->m_placements == placed && made.m_forward == 0.0f &&
				        made.m_buttons == button_duck && made.m_angles.m_y == 60.0f;
			}

			if( !falls )
				std::printf( "    clock falls: %s, track %.2f, %u placements\n", body_reason_name( replay.fell( ) ),
				             replay.track( ), rig->m_placements );

			return falls;
		}

		// something is in its way in the air for 5 ticks. then it takes its jump up
		// again where the game carried it: never further on than it would be by now,
		// and not once it landed.
		bool test_clock_brush( ) {
			using namespace recorded_partner;
			struct case_t {
				std::int32_t m_entity;  // the runner, or a light bridge
				float        m_x;       // where it is then: the track's place at 600 + x
				bool         m_lands;
				double       m_track;
			};

			bool ok = true;

			for( const case_t& one :
			     { case_t{ 2, 62.0f, false, 663.0 }, case_t{ 9, 62.0f, false, 663.0 }, case_t{ 2, 70.0f, false, 665.0 },
			       case_t{ 2, 62.0f, true, 660.0 }, case_t{ 2, 130.0f, false, 660.0 } } ) {
				hold_rig_t rig( jumping_run( ) );
				rig.m_entities[ 9 ].m_class = "projected_wall_entity";
				rig.m_runner.m_known        = true;
				rig.m_runner.m_position     = { 1000.0f, 1000.0f, 1000.0f };
				rig.m_replay.start( 1000 );
				rig.follow( 1000, 1059 );
				rig.m_in_way           = one.m_entity;
				rig.m_loose.m_grounded = one.m_lands;
				rig.m_loose.m_position = { one.m_x, 5.0f, 0.0f };
				rig.follow( 1060, 1064 );
				const bool fell = rig.m_replay.fell( ) ==
				                      ( one.m_entity == 2 ? body_reason_t::runner : body_reason_t::bridge ) &&
				                  rig.m_replay.track( ) == 660.0;
				rig.m_in_way = -1;
				rig.follow( 1065, 1065 );

				const bool up =
				    rig.m_replay.track( ) == one.m_track &&
				    ( rig.m_replay.fell( ) == body_reason_t::none ) == ( one.m_track > 660.0 ) &&
				    ( one.m_track == 660.0 ||
				      ( !rig.m_moved && rig.m_moved_to.m_x == static_cast< float >( one.m_track ) - 600.0f ) );
				if( !fell || !up ) {
					std::printf( "    clock brush: %d at %.0f, lands %d: fell %d, track %.2f\n", one.m_entity,
					             static_cast< double >( one.m_x ), one.m_lands, fell, rig.m_replay.track( ) );
					ok = false;
				}
			}

			return ok;
		}

		// it lands where the runner's bridge should be by then, and it isn't: released
		// there, it takes the end of its jump up again once the bridge came.
		bool test_clock_landing( ) {
			using namespace recorded_partner;
			replay_demo_t demo = jumping_run( );

			for( std::int32_t tick = 600; tick < 700; ++tick ) {
				demos::track_moment_t moment{ };
				moment.m_tick     = tick;
				moment.m_position = { 1000.0f, 1000.0f, 1000.0f };
				demo.m_runner_moments.push_back( moment );
			}

			body_item_t bridge{ };
			bridge.m_kind       = body_item_kind_t::floor;
			bridge.m_tick       = 680;
			bridge.m_until      = 699;
			bridge.m_gates[ 0 ] = bridge.m_gates[ 1 ] = bridge.m_state = -1;
			bridge.m_carrier                                           = 0;
			bridge.m_verdict                                           = body_verdict_t::trusted;
			bridge.m_trusted_until                                     = 682;
			demo.m_items.push_back( bridge );

			// said once, though it goes over that tick again.
			partner_signal_t ping{ };
			ping.m_tick    = 680;
			ping.m_command = "landed";
			demo.m_signals.push_back( ping );
			hold_rig_t rig( std::move( demo ) );
			rig.m_runner.m_known    = true;
			rig.m_runner.m_position = { 1000.0f, 1000.0f, 1000.0f };
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1078 );
			rig.m_floor = false;

			std::int32_t tick{ 1079 };
			for( ; tick < 1200 && rig.m_replay.fell( ) == body_reason_t::none; ++tick )
				rig.follow( tick, tick );

			const double away      = rig.m_replay.track( );
			const bool   released  = rig.m_replay.fell( ) == body_reason_t::floor && away >= 680.0 && away <= 682.0;
			rig.m_loose.m_position = { 78.0f, 0.0f, -10.0f };
			rig.follow( tick, tick + 5 );
			const bool stays = rig.m_replay.fell( ) == body_reason_t::floor && rig.m_replay.track( ) == away;
			rig.m_floor      = true;
			rig.follow( tick + 6, tick + 6 );
			const bool up = rig.m_replay.fell( ) == body_reason_t::none && rig.m_replay.track( ) < 681.0;
			rig.follow( tick + 7, tick + 12 );

			const auto said = std::count( rig.m_signals.begin( ), rig.m_signals.end( ), "landed" );
			if( !( released && stays && up && said == 1 ) )
				std::printf( "    clock landing: released %d at %.1f (%d), stays %d, up %d at %.1f, said %d\n",
				             released, away, static_cast< int >( rig.m_replay.fell( ) ), stays, up,
				             rig.m_replay.track( ), static_cast< int >( said ) );

			return released && stays && up && said == 1;
		}

		// its way is shut as it leaves the ground: a body still on the ground stands
		// at its takeoff, and jumps once the way is free.
		bool test_clock_not_off_yet( ) {
			using namespace recorded_partner;
			hold_rig_t rig( jumping_run( ) );
			rig.m_runner.m_known    = true;
			rig.m_runner.m_position = { 1000.0f, 1000.0f, 1000.0f };
			rig.m_grounded          = true;
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1050 );
			rig.m_in_way = 2;
			rig.follow( 1051, 1060 );
			const bool stands = rig.m_replay.fell( ) == body_reason_t::none &&
			                    rig.m_replay.stand( ) == body_reason_t::runner && rig.m_replay.track( ) == 650.0 &&
			                    rig.m_moved_to.m_x == 50.0f;
			rig.m_in_way = -1;
			rig.follow( 1061, 1063 );

			if( !stands || rig.m_replay.track( ) != 652.0 )
				std::printf( "    clock not off yet: stands %d, track %.2f\n", stands, rig.m_replay.track( ) );

			return stands && rig.m_replay.track( ) == 652.0;
		}

		// what it stands on goes away, also while a link holds it there: it falls
		// at once, and for good.
		bool test_clock_floor_goes( ) {
			using namespace recorded_partner;
			replay_demo_t demo = linked_run( { link_at( link_kind_t::gate, link_side_t::wait ) } );
			demo.m_on_ground.assign( 700, true );
			body_item_t bridge{ };
			bridge.m_kind  = body_item_kind_t::floor;
			bridge.m_tick  = 640;
			bridge.m_until = 699;
			demo.m_items.push_back( bridge );
			hold_rig_t rig( demo );
			door_world( rig, 0 );
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1100 );
			const bool stood = rig.m_replay.track( ) == 650.0 && rig.m_replay.blocked_link( ) == 0;
			rig.m_floor      = false;
			rig.follow( 1101, 1101 );
			const bool fell = stood && rig.m_replay.fell( ) == body_reason_t::floor && rig.m_replay.blocked_link( ) < 0;
			rig.m_floor     = true;
			rig.follow( 1102, 1250 );

			const bool stays = fell && rig.m_replay.fell( ) == body_reason_t::floor && rig.m_replay.track( ) == 650.0;
			if( !stays )
				std::printf( "    clock floor goes: stood %d fell %d (%.2f, %s)\n", stood, fell, rig.m_replay.track( ),
				             body_reason_name( rig.m_replay.fell( ) ) );

			// a lift it lands on is late: it stands for it as long as a map's button
			// makes it wait, and falls when it doesn't come.
			for( const bool comes : { true, false } ) {
				replay_demo_t lands = jumping_run( );
				bridge.m_tick       = 680;
				lands.m_items       = { bridge };
				hold_rig_t lift( lands );
				lift.m_replay.start( 1000 );
				lift.m_floor = false;
				lift.follow( 1000, 1083 + outcome_late );
				const bool waits = lift.m_replay.fell( ) == body_reason_t::none &&
				                   lift.m_replay.stand( ) == body_reason_t::floor && lift.m_replay.track( ) == 683.0;
				lift.m_floor = comes;
				lift.follow( 1084 + outcome_late, 1085 + outcome_late );

				if( !waits || lift.m_replay.fell( ) != ( comes ? body_reason_t::none : body_reason_t::floor ) ||
				    ( comes && lift.m_replay.track( ) <= 683.0 ) ) {
					std::printf( "    clock floor goes: late, comes %d waits %d (%.2f, %s)\n", comes, waits,
					             lift.m_replay.track( ), body_reason_name( lift.m_replay.fell( ) ) );

					return false;
				}
			}

			return stays;
		}

		// a savestate taken off its track loads off it; one taken on it, on it.
		bool test_clock_fell_savestate( ) {
			using namespace recorded_partner;
			hold_rig_t on( jumping_run( ) );
			on.m_replay.start( 1000 );
			on.follow( 1000, 1040 );
			clock_save_t before, fallen;
			on.m_replay.save_clock( before );
			const auto rig          = released( );
			rig->m_loose.m_position = { 60.0f, 0.0f, -500.0f };
			rig->follow( 1061, 1080 );
			rig->m_replay.save_clock( fallen );
			rig->m_replay.load_clock( before );
			rig->follow( 1041, 1045 );
			const bool plays = rig->m_replay.fell( ) == body_reason_t::none &&
			                   rig->m_replay.stand( ) == body_reason_t::none && rig->m_replay.track( ) == 645.0;
			rig->m_replay.load_clock( fallen );
			const player_command_t made = rig->command( 1081 );
			rig->follow( 1081, 1090 );

			const bool loaded = rig->m_replay.fell( ) == body_reason_t::bridge &&
			                    rig->m_replay.stand( ) == body_reason_t::bridge && made.m_buttons == button_duck &&
			                    made.m_angles.m_y == 60.0f;
			if( !( plays && loaded ) )
				std::printf( "    clock fell savestate: plays %d loaded %d\n", plays, loaded );

			return plays && loaded;
		}

		// beside its path: a savestate keeps where it was, a new start doesn't, and Exact
		// is never beside it.
		bool test_clock_aside( ) {
			using namespace recorded_partner;
			const auto run = []( ) {
				replay_demo_t demo = walking_run( );
				demo.m_on_ground.assign( 700, true );
				body_item_t trip{ };
				trip.m_kind        = body_item_kind_t::trip;
				trip.m_tick        = 690;
				trip.m_until       = 690;
				trip.m_gates[ 0 ]  = 0;
				trip.m_gates[ 1 ]  = 1;
				trip.m_clear       = 685;
				trip.m_stand       = 685;
				trip.m_clear_after = 695;
				demo.m_items.push_back( trip );
				demo.m_gates.assign( 2, named( "blue portal 1", gate_kind_t::portal ) );
				demo.m_gates[ 0 ].m_position = { 0.0f, 0.0f, 0.0f };
				demo.m_gates[ 1 ].m_position = { 1000.0f, 0.0f, 0.0f };

				return demo;
			};

			const auto world = []( hold_rig_t& rig ) {
				portal_world( rig, { 0.0f, 100.0f, 0.0f }, { 1000.0f, 0.0f, 0.0f }, true );
			};

			hold_rig_t rig( run( ) );
			world( rig );
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1074 );
			const float  off = rig.m_moved_to.m_y;
			clock_save_t kept;
			rig.m_replay.save_clock( kept );
			rig.follow( 1075, 1080 );
			const float further = rig.m_moved_to.m_y;
			rig.m_replay.load_clock( kept );
			rig.follow( 1075, 1075 );
			const float loaded = rig.m_moved_to.m_y;
			rig.m_replay.start( 2000 );
			rig.follow( 2000, 2001 );
			const float started = rig.m_moved_to.m_y;

			hold_rig_t exact( run( ) );
			world( exact );
			exact.m_replay.set_exact( true );
			exact.m_replay.start( 1000 );
			bool never = true;

			for( std::int32_t tick = 1000; tick < 1090; ++tick ) {
				exact.follow( tick, tick );
				never = never && exact.m_moved_to.m_y == 0.0f;
			}

			const bool ok = off > 0.0f && further > off && loaded > off && loaded < further && started == 0.0f && never;
			if( !ok )
				std::printf( "    clock aside: %.2f, on %.2f, loaded %.2f, started %.2f, exact %d\n",
				             static_cast< double >( off ), static_cast< double >( further ),
				             static_cast< double >( loaded ), static_cast< double >( started ), never );

			return ok;
		}

		// nothing hurts the partner while its run plays, also after a spawn set
		// its damage afresh and at a track's end; a player it leaves can be hurt
		// as before.
		bool test_clock_no_damage( ) {
			using namespace recorded_partner;

			for( const bool exact : { false, true } ) {
				hold_rig_t rig;
				rig.m_entities[ 1 ].m_class = "player";
				rig.m_field                 = "m_takedamage";
				rig.m_value                 = 2;
				rig.m_replay.set_exact( exact );
				rig.m_replay.start( 1000 );
				rig.follow( 1000, 1010 );
				const bool taken = rig.m_value == 0;
				rig.m_value      = 2;
				rig.follow( 1011, 1011 );
				const bool spawned = rig.m_value == 0 && rig.m_replay.track( ) == 611.0;
				rig.m_replay.clear( );

				if( !( taken && spawned && rig.m_value == 2 ) ) {
					std::printf( "    clock no damage: exact %d taken %d spawned %d, then %d\n", exact, taken, spawned,
					             static_cast< int >( rig.m_value ) );

					return false;
				}
			}

			return true;
		}

		// a free link is passed at rate 1; on time its loitering plays as
		// recorded, and late (a 30 tick hold at 610) the loitering takes the
		// lateness back up to its block, never past the recording's time.
		bool test_clock_free( ) {
			using namespace recorded_partner;
			link_t door   = link_at( link_kind_t::gate, link_side_t::wait );
			door.m_loiter = 630;
			hold_rig_t rig( linked_run( { door } ) );
			door_world( rig, 1 );
			rig.m_replay.start( 1000 );
			const bool rate = on_time( rig, 1000, 1080 ) && rig.m_replay.waited( ) == 0;

			hold_rig_t late( linked_run( { door } ) );
			door_world( late, 1 );
			late.m_replay.hold( 610, 30 );
			late.m_replay.start( 1000 );
			late.follow( 1000, 1060 );
			const bool behind = late.m_replay.track( ) == 630.0;
			late.follow( 1061, 1061 );
			const bool skipped = rate && behind && late.m_replay.track( ) == 651.0;
			late.follow( 1062, 1100 );
			const bool kept_late = skipped && late.m_replay.track( ) == 690.0;

			if( !kept_late )
				std::printf( "    clock free: on time %d behind %d skipped %d kept late %d (%.1f)\n", rate, behind,
				             skipped, kept_late, late.m_replay.track( ) );

			return kept_late;
		}

		// the runner's portal gun at entity 10 (pair 7), its portals 20 (1)
		// and 21 (2) at one and two; the partner's (pair 8) at 22 and 23.
		void portal_world( hold_rig_t& rig, const vector_t& one, const vector_t& two, bool placed ) {
			door_world( rig, 0 );
			const auto put = [ & ]( std::int32_t index, const char* class_name, std::int32_t linkage, bool second,
			                        const vector_t& at ) {
				server_entity_t& entity = rig.m_entities[ static_cast< std::size_t >( index ) ];
				entity                  = { };
				entity.m_class          = class_name;
				entity.m_linkage        = linkage;
				entity.m_second         = second;
				entity.m_placed         = placed;
				entity.m_position       = at;
				entity.m_weapon         = -1;
			};

			put( 1, "player", -1, false, { } );
			put( 2, "player", -1, false, { } );
			rig.m_entities[ 1 ].m_weapon = 11;
			rig.m_entities[ 2 ].m_weapon = 10;
			put( 10, "weapon_portalgun", 7, false, { } );
			put( 11, "weapon_portalgun", 8, false, { } );
			put( 20, "prop_portal", 7, false, one );
			put( 21, "prop_portal", 7, true, two );
			put( 22, "prop_portal", 8, false, { 0.0f, 500.0f, 0.0f } );
			put( 23, "prop_portal", 8, true, { 1000.0f, 500.0f, 0.0f } );
		}

		// where a portal of the run's goes when others are in its place.
		bool test_place_clear( ) {
			using namespace recorded_partner;
			gate_t gate     = named( "blue portal 1", gate_kind_t::portal );
			gate.m_position = { 896.0f, 516.3f, -208.7f };
			gate.m_angles   = { 0.0f, 180.0f, 0.0f };
			const auto put  = [ & ]( const std::vector< vector_t >& live, float usable_from, const vector_t& wanted ) {
                vector_t   place{ };
                const bool found =
                    place_clear( gate, live, [ & ]( const vector_t& at ) { return at.m_y >= usable_from; }, place );

                return found && apart( place, wanted ) < 0.1f;
			};

			constexpr vector_t theirs{ 896.0f, 494.8f, -232.9f };
			vector_t           none{ };

			// the run's own place: nothing there, or their portal where the run had it.
			const bool stays = put( { }, -1e6f, gate.m_position ) &&
			                   put( { { 896.0f, 419.2f, -264.0f } }, -1e6f, gate.m_position );

			// Team Retrieval: beside theirs; on its other side, where a third is in the way.
			const bool beside = put( { theirs }, -1e6f, { 896.0f, 559.8f, -208.7f } );
			const bool other  = put( { theirs, { 896.0f, 590.0f, -208.7f } }, -1e6f, { 896.0f, 429.8f, -208.7f } );

			const bool no_way = !place_clear( gate, { theirs }, []( const vector_t& ) { return false; }, none );
			if( !( stays && beside && other && no_way ) )
				std::printf( "    place clear: stays %d beside %d other %d no way %d\n", stays, beside, other, no_way );

			return stays && beside && other && no_way;
		}

		// Team Retrieval's blue: its shot at 639 (650 here) lands beside the player's
		// portal in the run and on it in our game, with a trip through that pair to come.
		bool test_spares_portals( ) {
			using namespace recorded_partner;
			constexpr vector_t place{ 896.0f, 516.3f, -208.7f }, eye{ 50.0f, 0.0f, 64.0f }, low{ 50.0f, 0.0f, 28.0f };
			struct made_t {
				std::uint32_t m_buttons;
				vector_t      m_angles;
			};

			enum class run_t {
				as_is,
				took,
				moved,
				own_pair,
				over,
				over_needed,
				ducked,
				driven
			};

			const auto play = [ & ]( const vector_t& theirs, bool room, bool trips, std::vector< std::string >& ran,
			                         run_t run = run_t::as_is ) {
				replay_demo_t demo = walking_run( );
				demo.m_gates.assign( 2, named( "orange portal 2", gate_kind_t::portal ) );
				demo.m_gates[ 0 ].m_position = { 896.0f, 419.2f, -264.0f };
				demo.m_gates[ 0 ].m_angles   = { 0.0f, 180.0f, 0.0f };
				demo.m_gates[ 1 ].m_position = { 512.0f, 1058.0f, -375.1f };

				for( gate_t& gate : demo.m_gates ) {
					gate.m_owner = run == run_t::own_pair ? portal_owner( demo.m_robot )
					                                      : 3 - portal_owner( demo.m_robot );
					gate.m_open  = 610;
					gate.m_close = -1;
				}

				if( run == run_t::took || run == run_t::moved ) {
					demo.m_gates.push_back( demo.m_gates[ 0 ] );
					demo.m_gates.back( ).m_owner    = 3 - portal_owner( demo.m_robot );
					demo.m_gates.back( ).m_open     = 620;
					demo.m_gates.back( ).m_close    = run == run_t::took ? 651 : 640;
					demo.m_gates.back( ).m_position = theirs;
				}

				if( trips ) {
					body_item_t trip{ };
					trip.m_kind       = body_item_kind_t::trip;
					trip.m_tick       = 670;
					trip.m_until      = 670;
					trip.m_gates[ 0 ] = 0;
					trip.m_gates[ 1 ] = 1;
					demo.m_items.push_back( trip );
				}

				partner_outcome_t shot{ };
				shot.m_kind     = outcome_kind_t::portal;
				shot.m_tick     = 651;
				shot.m_entity   = -1;
				shot.m_portal   = 1;
				shot.m_position = place;
				shot.m_angles   = { 0.0f, 180.0f, 0.0f };
				shot.m_needed   = run == run_t::over_needed ? 680 : -1;
				demo.m_outcomes.push_back( shot );

				if( run == run_t::ducked )
					demo.m_runner_states = { { 600, -1.0f, true, true } };

				for( std::size_t index = 50; index < 53; ++index ) {
					demo.m_commands[ index ].m_command.m_buttons |= button_attack;
					demo.m_commands[ index ].m_command.m_angles = facing( run == run_t::ducked ? low : eye, place );
				}

				hold_rig_t rig( std::move( demo ) );
				rig.m_replay.set_gives_way( run != run_t::driven );
				portal_world( rig, { 512.0f, 963.4f, -377.5f }, theirs, true );
				rig.m_floor = room;

				if( run == run_t::over || run == run_t::over_needed )
					rig.m_floor_from = -200.0f;

				rig.m_replay.start( 1000 );
				made_t made{ };

				for( std::int32_t tick = 1000; tick < 1090; ++tick ) {
					rig.follow( tick, tick );
					player_command_t command{ };
					if( !rig.m_source( rig.m_source_context, tick, command ) ||
					    ( command.m_buttons & button_attack ) == 0 )
						continue;

					if( made.m_buttons == 0 )
						made = { command.m_buttons, command.m_angles };
				}

				ran = rig.m_signals;
				return made;
			};

			constexpr vector_t         on{ 896.0f, 494.8f, -232.9f }, off{ 896.0f, 419.2f, -264.0f };
			std::vector< std::string > ran;
			const auto                 aims = [ & ]( const made_t& made, const vector_t& at ) {
                return made.m_buttons != 0 && view_apart( made.m_angles, facing( eye, at ) ) < 0.1f;
			};

			const bool beside = aims( play( on, true, true, ran ), { 896.0f, 559.8f, -208.7f } );
			const bool as_run = aims( play( off, true, true, ran ), place ) &&
			                    aims( play( on, true, false, ran ), place );

			// no room: as in the run.
			const bool no_room = aims( play( on, false, true, ran ), place );

			// the run's own shot took theirs down there (Funnel Maze's 758); the trip is
			// through its own pair (Maintenance's 1455).
			const bool took = aims( play( on, true, true, ran, run_t::took ), place ) &&
			                  aims( play( on, true, true, ran, run_t::own_pair ), place );

			// it stood there in the run and a late player hasn't moved it yet; the player the
			// test drives shoots as in the run.
			const bool left = aims( play( on, true, true, ran, run_t::moved ), place ) &&
			                  aims( play( on, true, true, ran, run_t::driven ), place );

			// only over theirs is room, too far up for its own way through there later.
			constexpr vector_t high{ 896.0f, 494.8f, -190.0f };
			const bool         over = aims( play( high, true, true, ran, run_t::over ), { 896.0f, 516.3f, -77.0f } ) &&
			                  aims( play( high, true, true, ran, run_t::over_needed ), place );

			// crouched, from the crouched eye.
			const bool crouched = view_apart( play( on, true, true, ran, run_t::ducked ).m_angles,
			                                  facing( low, { 896.0f, 559.8f, -208.7f } ) ) < 0.02f;
			if( !( left && over && crouched ) )
				std::printf( "    spares portals: left alone %d over %d crouched %d\n", left, over, crouched );

			if( !( beside && as_run && no_room && took ) )
				std::printf( "    spares portals: beside %d as the run %d no room %d left alone %d\n", beside, as_run,
				             no_room, took );

			return beside && as_run && no_room && took && left && over && crouched;
		}

		// the runner through their pair where it stands beside the recording's: it
		// is the tie's. one on another surface isn't.
		bool test_clock_tie_portals_beside( ) {
			using namespace recorded_partner;
			const auto passes = []( const vector_t& at ) {
				hold_rig_t rig( tied_run( { tie_at( thing_kind_t::portals, 650, 610 ) } ) );
				portal_world( rig, { }, { }, true );
				rig.m_entities[ 22 ].m_position = at;
				rig.m_replay.start( 1000 );
				rig.m_runner.m_position = at;
				rig.follow( 1000, 1055 );

				if( rig.m_replay.track( ) != 650.0 )
					return false;

				rig.m_runner.m_position = { 1000.0f, 500.0f, 0.0f };
				rig.follow( 1056, 1060 );

				return rig.m_replay.track( ) > 650.0;
			};

			return passes( { 0.0f, 315.4f, 0.0f } ) && !passes( { 40.0f, 315.4f, 0.0f } );
		}

		// each of the runner's touches (Rule 5's table) as our game tells it: at 650
		// the partner keeps the thing until they have touched it and are off it
		// again. the same of a thing that isn't the partner's isn't one.
		bool test_clock_tie_touches( ) {
			using namespace recorded_partner;
			constexpr vector_t away{ 1000.0f, 1000.0f, 1000.0f };
			struct case_t {
				const char*  m_what;
				thing_kind_t m_kind;
				void ( *m_wrong )( hold_rig_t& rig );
				void ( *m_right )( hold_rig_t& rig );
			};

			static constexpr case_t cases[]{
			    { "portals", thing_kind_t::portals,
			      []( hold_rig_t& rig ) { rig.m_runner.m_position = { 0.0f, 500.0f, 0.0f }; },
			      []( hold_rig_t& rig ) { rig.m_runner.m_position = { 1000.0f, 500.0f, 0.0f }; } },
			    { "bridge", thing_kind_t::bridge, []( hold_rig_t& rig ) { rig.set( 2, "m_hGroundEntity", 31 ); },
			      []( hold_rig_t& rig ) { rig.set( 2, "m_hGroundEntity", 30 ); } },
			    { "bridge, in the air", thing_kind_t::bridge,
			      []( hold_rig_t& rig ) {
				      rig.m_runner.m_grounded = false;
				      rig.m_under             = 31;
			      },
			      []( hold_rig_t& rig ) {
				      rig.m_runner.m_grounded = false;
				      rig.m_under             = 30;
			      } },
			    { "funnel", thing_kind_t::funnel,
			      []( hold_rig_t& rig ) { rig.set( 2, "m_PortalLocal.m_hTractorBeam", 43 ); },
			      []( hold_rig_t& rig ) { rig.set( 2, "m_PortalLocal.m_hTractorBeam", 41 ); } },
			    { "gate", thing_kind_t::gate,
			      []( hold_rig_t& rig ) { rig.m_runner.m_position = { 400.0f, 0.0f, 0.0f }; },
			      []( hold_rig_t& rig ) { rig.m_runner.m_position = tie_gate; } },
			    { "body", thing_kind_t::body, []( hold_rig_t& rig ) { rig.set( 2, "m_hGroundEntity", 3 ); },
			      []( hold_rig_t& rig ) { rig.set( 2, "m_hGroundEntity", 1 ); } },
			    { "body, in the air", thing_kind_t::body,
			      []( hold_rig_t& rig ) {
				      rig.m_runner.m_grounded = false;
				      rig.m_runner.m_position = { 90.0f, 0.0f, 0.0f };
			      },
			      []( hold_rig_t& rig ) {
				      rig.m_runner.m_grounded = false;
				      rig.m_runner.m_position = { 83.0f, 0.0f, 0.0f };
			      } },
			    { "object", thing_kind_t::object, []( hold_rig_t& rig ) { rig.set( 2, "m_hAttachedObject", 8 ); },
			      []( hold_rig_t& rig ) { rig.set( 2, "m_hAttachedObject", 7 ); } },
			};

			bool ok = true;

			for( const case_t& one : cases ) {
				hold_rig_t rig( tied_run( { tie_at( one.m_kind, 650, 610 ) } ) );
				portal_world( rig, { }, { }, true );

				// a bridge and a funnel out of the partner's portals, and one of
				// each out of nothing of theirs.
				rig.m_entities[ 30 ].m_class = rig.m_entities[ 31 ].m_class = "projected_wall_entity";
				rig.m_entities[ 40 ].m_class = rig.m_entities[ 42 ].m_class = "projected_tractor_beam_entity";
				rig.set( 30, "m_hSourcePortal", 22 );
				rig.set( 31, "m_hSourcePortal", -1 );
				rig.set( 40, "m_hSourcePortal", 23 );
				rig.set( 40, "m_hTractorBeamTrigger", 41 );
				rig.set( 42, "m_hSourcePortal", -1 );
				rig.set( 42, "m_hTractorBeamTrigger", 43 );
				const auto off = [ & ] {
					rig.m_runner.m_position = away;
					rig.m_runner.m_grounded = true;
					rig.m_under             = -1;
					rig.set( 2, "m_hGroundEntity", 0 );
					rig.set( 2, "m_PortalLocal.m_hTractorBeam", -1 );
					rig.set( 2, "m_hAttachedObject", -1 );
				};

				const auto stands = [ & ] {
					return rig.m_replay.track( ) == 650.0 && rig.m_replay.stand( ) == body_reason_t::keep &&
					       rig.m_replay.stand_tie( ) == 0;
				};

				off( );
				rig.m_replay.start( 1000 );
				rig.follow( 1000, 1100 );
				const bool waits = stands( );
				one.m_wrong( rig );
				rig.follow( 1101, 1110 );
				const bool not_theirs = rig.m_replay.track( ) == 650.0;

				if( one.m_kind != thing_kind_t::portals )
					off( );

				rig.follow( 1111, 1112 );
				const bool still = stands( );
				one.m_right( rig );
				rig.follow( 1113, 1120 );

				// a trip and a taken object are done at once; the rest until they are off it.
				const bool at_once = one.m_kind == thing_kind_t::portals || one.m_kind == thing_kind_t::object;
				const bool on      = at_once ? rig.m_replay.track( ) > 650.0 : stands( );
				off( );
				rig.follow( 1121, 1125 );

				const bool goes = rig.m_replay.track( ) > 650.0 && rig.m_replay.stand( ) == body_reason_t::none;
				if( !( waits && not_theirs && still && on && goes ) ) {
					std::printf(
					    "    clock tie touches, %s: waits %d not theirs %d still %d on %d goes %d (%.2f, %s)\n",
					    one.m_what, waits, not_theirs, still, on, goes, rig.m_replay.track( ),
					    body_reason_name( rig.m_replay.stand( ) ) );
					ok = false;
				}
			}

			return ok;
		}

		// where the runner is each time through the partner's pair.
		void through_pair( hold_rig_t& rig, std::int32_t tick ) {
			rig.m_runner.m_position = { 0.0f, 500.0f, 0.0f };
			rig.follow( tick, tick );
			rig.m_runner.m_position = { 1000.0f, 500.0f, 0.0f };
			rig.follow( tick + 1, tick + 1 );
		}

		// a keep of its pair for two trips, with the door's link where it stands
		// too: each holds it alone. a savestate puts back how far the runner was. a
		// field the game hasn't keeps nothing.
		bool test_clock_tie_keep( ) {
			using namespace recorded_partner;
			replay_demo_t demo         = tied_run( { tie_at( thing_kind_t::portals, 650, 610 ) } );
			demo.m_ties[ 0 ].m_uses    = 2;
			demo.m_links               = { link_at( link_kind_t::gate, link_side_t::wait ) };
			demo.m_links[ 0 ].m_loiter = 650;
			hold_rig_t rig( demo );
			portal_world( rig, { }, { }, true );
			rig.set( 5, "m_nSequence", 0 );
			Replay& replay = rig.m_replay;
			replay.start( 1000 );
			rig.follow( 1000, 1100 );
			through_pair( rig, 1101 );
			rig.set( 5, "m_nSequence", 1 );
			rig.follow( 1103, 1110 );
			const bool tied = replay.track( ) == 650.0 && replay.stand( ) == body_reason_t::keep &&
			                  replay.link_states( )[ 0 ].m_free;
			clock_save_t save;
			replay.save_clock( save );
			through_pair( rig, 1111 );
			rig.follow( 1113, 1120 );
			const bool freed = replay.track( ) > 655.0;
			replay.load_clock( save );
			rig.follow( 1111, 1120 );
			const bool loaded = replay.track( ) == 650.0 && replay.stand( ) == body_reason_t::keep;
			through_pair( rig, 1121 );
			rig.follow( 1123, 1130 );
			const bool again = replay.track( ) > 655.0;

			// the runner first, the door still shut.
			hold_rig_t shut( demo );
			portal_world( shut, { }, { }, true );
			shut.set( 5, "m_nSequence", 0 );
			shut.m_replay.start( 1000 );
			shut.follow( 1000, 1100 );
			through_pair( shut, 1101 );
			through_pair( shut, 1103 );
			shut.follow( 1105, 1110 );
			const bool linked = shut.m_replay.track( ) == 650.0 && shut.m_replay.stand( ) == body_reason_t::none &&
			                    shut.m_replay.blocked_link( ) == 0;

			hold_rig_t unread( tied_run( { tie_at( thing_kind_t::funnel, 650, 610 ) } ) );
			portal_world( unread, { }, { }, true );
			unread.m_replay.start( 1000 );
			unread.follow( 1000, 1080 );
			const bool nothing = unread.m_replay.track( ) == 680.0;

			// the runner's shot takes a portal of its pair down: nothing to keep. one that
			// never was up is still to come.
			const auto without = [ & ]( bool was_up ) {
				hold_rig_t taken( tied_run( { tie_at( thing_kind_t::portals, 650, 610 ) } ) );
				portal_world( taken, { }, { }, was_up );
				taken.m_replay.start( 1000 );
				taken.follow( 1000, 1080 );
				const bool stood = taken.m_replay.track( ) == 650.0 && taken.m_replay.stand( ) == body_reason_t::keep;
				taken.m_entities[ 23 ].m_placed = false;
				taken.follow( 1081, 1090 );

				return stood && ( taken.m_replay.track( ) > 655.0 ) == was_up;
			};

			const bool gone = without( true ) && without( false );
			if( !( tied && freed && loaded && again && linked && nothing && gone ) )
				std::printf(
				    "    clock tie keep: tied %d freed %d loaded %d again %d linked %d unread %d (%.2f) gone %d\n",
				    tied, freed, loaded, again, linked, nothing, unread.m_replay.track( ), gone );

			return tied && freed && loaded && again && linked && nothing && gone;
		}

		// late behind a link, it skips its loitering before the next up to a tie on
		// the way, not past it.
		bool test_clock_tie_loitering( ) {
			using namespace recorded_partner;
			link_t late        = link_at( link_kind_t::press, link_side_t::wait, 620 );
			late.m_place       = tie_gate;
			late.m_reach       = 10.0f;
			link_t next        = link_at( link_kind_t::gate, link_side_t::wait, 675 );
			next.m_loiter      = 650;
			replay_demo_t demo = tied_run( { tie_at( thing_kind_t::portals, 660, 630 ) } );
			demo.m_links       = { late, next };
			hold_rig_t rig( demo );
			portal_world( rig, { }, { }, true );
			rig.set( 5, "m_nSequence", 1 );
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1100 );
			const bool stood        = rig.m_replay.track( ) == 620.0;
			rig.m_runner.m_position = tie_gate;
			rig.follow( 1101, 1135 );
			const bool skipped = rig.m_replay.track( ) == 660.0 && rig.m_replay.stand( ) == body_reason_t::keep;
			rig.follow( 1136, 1200 );

			const bool stays = rig.m_replay.track( ) == 660.0;
			if( !( stood && skipped && stays ) )
				std::printf( "    clock tie loitering: stood %d skipped %d stays %d (%.2f)\n", stood, skipped, stays,
				             rig.m_replay.track( ) );

			return stood && skipped && stays;
		}

		// what it hands over: the run's flight of the object isn't played before
		// the runner has it, nor out of their hands after.
		bool test_clock_tie_hands_over( ) {
			using namespace recorded_partner;
			bool ok = true;

			for( const bool tied : { true, false } ) {
				replay_demo_t demo = tied_run( { } );

				if( tied )
					demo.m_ties = { tie_at( thing_kind_t::object, 650, 640 ) };

				partner_drop_t drop{ };
				drop.m_entity = 7;
				drop.m_from   = 645;
				drop.m_to     = 670;
				drop.m_check  = 695;

				for( std::int32_t tick = 645; tick <= 670; ++tick )
					drop.m_path.push_back(
					    { tick, { static_cast< float >( tick - 600 ), 40.0f, 0.0f }, { }, { }, 0, 0, tick } );

				demo.m_drops.push_back( drop );
				hold_rig_t rig( demo, true );
				door_world( rig, 0 );
				rig.m_entities[ 1 ].m_class = rig.m_entities[ 2 ].m_class = "player";
				rig.m_entities[ 7 ].m_class                               = "prop_weighted_cube";
				rig.m_entities[ 7 ].m_position                            = { 50.0f, 0.0f, 40.0f };
				rig.set( 2, "m_hAttachedObject", -1 );
				rig.m_replay.start( 1000 );
				rig.follow( 1000, 1100 );
				const bool stays = rig.m_entities[ 7 ].m_position.m_y == 0.0f && rig.m_replay.track( ) == 650.0;
				rig.set( 2, "m_hAttachedObject", 7 );
				rig.follow( 1101, 1115 );

				const bool theirs = rig.m_entities[ 7 ].m_position.m_y == 0.0f && rig.m_replay.track( ) > 660.0;
				if( ( stays && theirs ) != tied ) {
					std::printf( "    clock tie hands over: tied %d stays %d theirs %d\n", tied, stays, theirs );
					ok = false;
				}
			}

			return ok;
		}

		// the partner stands at the link's 650 until free( ) at our 1151,
		// then goes on.
		template < typename free_t >
		bool stands_then_goes( hold_rig_t& rig, free_t free, const char* what ) {
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1150 );
			const bool stands = rig.m_replay.track( ) == 650.0 && rig.m_replay.blocked_link( ) == 0;
			free( );
			rig.follow( 1151, 1152 );

			const bool goes = rig.m_replay.track( ) > 650.0 && rig.m_replay.link_states( )[ 0 ].m_free;
			if( !( stands && goes ) )
				std::printf( "    %s: stands %d goes %d (%.2f)\n", what, stands, goes, rig.m_replay.track( ) );

			return stands && goes;
		}

		// gate waits by a field's value and by m_bDisabled; a field the game
		// hasn't is never waited for.
		bool test_clock_gate_wait( ) {
			using namespace recorded_partner;
			hold_rig_t door( linked_run( { link_at( link_kind_t::gate, link_side_t::wait ) } ) );
			door_world( door, 0 );
			const bool by_value = stands_then_goes( door, [ & ] { door.m_value = 1; }, "gate wait by value" );

			link_t fizzler              = link_at( link_kind_t::gate, link_side_t::wait );
			fizzler.m_gates[ 0 ].m_prop = gate_prop_t::disabled;
			hold_rig_t field( linked_run( { fizzler } ) );
			door_world( field, 0 );
			field.m_field = "m_bDisabled";
			const bool by_disabled =
			    stands_then_goes( field, [ & ] { field.m_value = 1; }, "gate wait by m_bDisabled" );

			hold_rig_t unreadable( linked_run( { link_at( link_kind_t::gate, link_side_t::wait ) } ) );
			door_world( unreadable, 0 );
			unreadable.m_field = "m_bSomethingElse";
			unreadable.m_replay.start( 1000 );

			const bool never = on_time( unreadable, 1000, 1080 ) && unreadable.m_replay.waited( ) == 0;
			if( !never )
				std::printf( "    gate wait unreadable: %.2f\n", unreadable.m_replay.track( ) );

			return by_value && by_disabled && never;
		}

		// presses (the runner's part heard, or the partner first), objects and
		// readies: each stands, then goes.
		bool test_clock_link_kinds( ) {
			using namespace recorded_partner;
			const vector_t place{ 300.0f, 0.0f, 0.0f };
			const auto     rig_for = [ & ]( link_t link ) {
                auto rig = std::make_unique< hold_rig_t >( linked_run( { link } ) );
                door_world( *rig, 0 );

                return rig;
			};

			const auto runner_to = []( hold_rig_t& rig, const vector_t& at ) {
				return [ &rig, at ] { rig.m_runner.m_position = at; };
			};

			bool all = true;

			link_t group       = link_at( link_kind_t::press, link_side_t::wait );
			group.m_gates[ 0 ] = named( "", gate_kind_t::door );
			copy_text( group.m_target, "manager" );
			auto heard = rig_for( group );
			all        = stands_then_goes(
                      *heard,
                      [ & ] {
                          // a part undone isn't one.
                          heard->m_replay.heard( "manager", "SetStateATrue", "", 1100 );
                          heard->m_replay.heard( "manager", "SetStateAFalse", "", 1100 );
                          heard->m_replay.heard( "manager", "SetValue", "1", 1100 );
                          heard->m_replay.heard( "manager", "SetValue", "0", 1100 );
                          heard->follow( 1151, 1151 );
                          all = all && heard->m_replay.track( ) == 650.0;
                          heard->m_replay.heard( "manager", "SetStateATrue", "", 1152 );
                      },
                      "press heard" ) &&
			      all;

			link_t first  = link_at( link_kind_t::press, link_side_t::wait );
			first.m_place = place;
			first.m_reach = 10.0f;
			auto pressed  = rig_for( first );
			all           = stands_then_goes( *pressed, runner_to( *pressed, { 320.0f, 0.0f, 0.0f } ),
			                                  "press, the partner first" ) &&
			      all;

			link_t object  = link_at( link_kind_t::object, link_side_t::wait );
			object.m_place = place;
			auto brought   = rig_for( object );
			all            = stands_then_goes(
                      *brought,
                      [ & ] {
                          brought->m_entities[ 7 ].m_class    = "prop_weighted_cube";
                          brought->m_entities[ 7 ].m_position = place;
                      },
                      "object" ) &&
			      all;

			link_t ready  = link_at( link_kind_t::gate, link_side_t::ready );
			ready.m_made  = 610;
			ready.m_place = place;
			ready.m_reach = 10.0f;
			auto readied  = rig_for( ready );
			all = stands_then_goes( *readied, runner_to( *readied, { 305.0f, 0.0f, 0.0f } ), "gate ready" ) && all;

			return all;
		}

		// a savestate saved standing puts the track and links back; start clears them.
		bool test_clock_savestates( ) {
			using namespace recorded_partner;
			hold_rig_t saved( linked_run( { link_at( link_kind_t::gate, link_side_t::wait ) } ) );
			door_world( saved, 0 );
			saved.m_replay.start( 1000 );
			saved.follow( 1000, 1150 );
			clock_save_t save;
			saved.m_replay.save_clock( save );
			const std::int32_t blocked = saved.m_replay.link_states( )[ 0 ].m_blocked;
			saved.m_value              = 1;
			saved.follow( 1151, 1170 );
			const bool on_after = saved.m_replay.track( ) > 660.0;
			saved.m_replay.load_clock( save );
			const bool loaded = on_after && saved.m_replay.track( ) == 650.0 &&
			                    !saved.m_replay.link_states( )[ 0 ].m_free &&
			                    saved.m_replay.link_states( )[ 0 ].m_blocked == blocked && blocked > 0;
			saved.m_replay.start( 2000 );

			const bool cleared = saved.m_replay.track( ) == 600.0 &&
			                     saved.m_replay.link_states( )[ 0 ].m_blocked == 0 && saved.m_replay.waited( ) == 0;
			if( !( loaded && cleared ) )
				std::printf( "    clock savestates: loaded %d cleared %d\n", loaded, cleared );

			return loaded && cleared;
		}

		// Exact: the track plays one tick a tick whatever the links
		// and the runner do, no link's state touched, no loitering skipped,
		// signals at their ticks; its last command played as recorded,
		// then it ends. the choice takes effect at the next start.
		bool test_clock_exact( ) {
			using namespace recorded_partner;
			link_t door   = link_at( link_kind_t::gate, link_side_t::wait );
			door.m_loiter = 630;
			hold_rig_t rig( linked_run( { door } ) );
			door_world( rig, 0 );
			rig.m_runner.m_position = { 45.0f, 0.0f, 0.0f };
			Replay& replay          = rig.m_replay;
			replay.set_exact( true );
			const bool next = !replay.exact( );
			replay.start( 1000 );
			const bool exact  = next && replay.exact( );
			bool       pinged = true;

			for( std::int32_t tick = 1000; tick <= 1099; ++tick ) {
				rig.follow( tick, tick );
				pinged = pinged && rig.m_signals.size( ) == ( tick >= 1030 ? 1u : 0u );
			}

			const link_state_t& state = replay.link_states( )[ 0 ];
			const bool played = pinged && replay.track( ) == 699.0 && replay.waited( ) == 0 && state.m_since < 0 &&
			                    !state.m_free && state.m_blocked == 0;
			const bool     last = rig.m_moved_to.m_x == 99.0f && rig.m_velocity.m_x != 0.0f;
			player_state_t player{ };
			player.m_known  = true;
			const bool ends = replay.follow( 1100, player ) == follow_t::ended;
			replay.set_exact( false );

			const bool kept = replay.exact( );
			if( !( exact && played && last && ends && kept ) )
				std::printf( "    clock exact: exact %d played %d (%d %.1f %d) last %d (%.1f) ends %d kept %d\n", exact,
				             played, pinged, replay.track( ), replay.waited( ), last,
				             static_cast< double >( rig.m_moved_to.m_x ), ends, kept );

			return exact && played && last && ends && kept;
		}

		// #1529: Turret Ninja's world record (97171 the blue host, 97172 the
		// orange guest), from P2SR_TEST_DEMOS: orange holds the
		// reflection cube in turretLaser_laser_2's beam, which strikes it on
		// the laser's thinks at 1007 and 1010 (the host's packets, one a
		// tick); the guest's own come 5 ticks apart and say none.
		bool test_world_record_laser_strikes( ) {
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;

			if( folder.empty( ) || !read_board_demo( folder, "97172", probe ) ) {
				std::printf( "    world record laser strikes: skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return true;
			}

			recorded_partner::replay_demo_t orange;
			const bool                      read = replay_of( folder, "97172", "97171", 1, orange );
			recorded_partner::strikes_on_held( orange.m_strikes, orange.m_held );
			const auto& strikes = orange.m_strikes;
			const bool  ok      = read && strikes.size( ) >= 2 && strikes[ 0 ].m_tick == 1007 &&
			                strikes[ 1 ].m_tick == 1010 &&
			                std::all_of( strikes.begin( ), strikes.end( ), []( const demos::laser_strike_t& strike ) {
				                return std::strcmp( strike.m_name, "turretLaser_laser_2" ) == 0;
			                } );

			if( !ok ) {
				std::printf( "    world record laser strikes: read %d, %zu on what orange held\n", read ? 1 : 0,
				             strikes.size( ) );

				for( const demos::laser_strike_t& strike : strikes )
					std::printf( "      %d %s %.1f %.1f %.1f\n", strike.m_tick, strike.m_name,
					             static_cast< double >( strike.m_end.m_x ), static_cast< double >( strike.m_end.m_y ),
					             static_cast< double >( strike.m_end.m_z ) );
			}

			return ok;
		}

		// #1529: a strike on what the run held comes on our laser's think as
		// on the run's. the run's laser struck at 680, so its think saw what
		// the run's tick 679 had done: whatever our laser's phase, the track
		// plays 679 just before one of its thinks, at most 2 ticks later,
		// and on time up to ours in its hands.
		bool test_clock_laser_phase( ) {
			using namespace recorded_partner;
			bool ok = true;

			for( std::int32_t phase = 0; phase < static_cast< std::int32_t >( laser_think_ticks ); ++phase ) {
				replay_demo_t         demo = walking_run( );
				demos::laser_strike_t strike{ 680, 9, { }, {} };
				copy_text( strike.m_name, "laser" );
				demo.m_strikes.push_back( strike );

				// held from 640, ours in its hands from 660: none of it slows
				// before (a catch in flight).
				demos::demo_moment_t picked{ }, dropped{ };
				picked.m_tick      = 640;
				picked.m_position  = { 40.0f, 0.0f, eye_height };
				dropped.m_tick     = 700;
				dropped.m_position = { 100.0f, 0.0f, eye_height };
				demo.m_held        = { { 50, 640, 700, { picked, dropped } } };
				hold_rig_t rig( demo, true );
				rig.m_entities[ 50 ]         = { };
				rig.m_entities[ 50 ].m_class = "prop_weighted_cube";
				rig.m_entities[ 9 ]          = { };
				rig.m_entities[ 9 ].m_class  = "env_portal_laser";
				rig.m_entities[ 9 ].m_name   = "laser";
				rig.m_field                  = "m_nNextThinkTick";
				rig.m_replay.start( 1000 );
				bool on_think = false;

				for( std::int32_t tick = 1000; tick <= 1090; ++tick ) {
					// the think after this tick's, on the laser's phase.
					rig.m_value   = tick + 1 + ( ( phase - ( tick + 1 ) ) % 3 + 3 ) % 3;
					const float x = static_cast< float >( std::floor( rig.m_replay.track( ) ) - 600.0 );
					rig.m_entities[ 50 ].m_position = { tick < 1060 ? x + 500.0f : x, 0.0f, eye_height };
					rig.set( 1, "m_hAttachedObject", tick < 1060 ? -1 : 50 );
					rig.follow( tick, tick );

					if( ( tick + 1 ) % 3 == phase && std::floor( rig.m_replay.track( ) ) == 679.0 )
						on_think = true;

					if( tick == 1060 && rig.m_replay.track( ) != 660.0 )
						on_think = false;
				}

				// 90 ticks played from 600, less what it slowed.
				const double late = 690.0 - rig.m_replay.track( );
				if( !on_think || late < 0.0 || late > 2.0 + 1e-9 ) {
					std::printf( "    laser phase %d: on its think %d, %.2f ticks later\n", phase, on_think ? 1 : 0,
					             late );
					ok = false;
				}
			}

			return ok;
		}

		// what the partner's body stands for, each before its step from 650 (the
		// clock shows the recording's 650) and gone at our 1151: the partner
		// goes on that tick, and is given no commands before.
		bool test_clock_body( ) {
			using namespace recorded_partner;
			const auto run = []( body_item_kind_t kind, std::int32_t from, std::int32_t to ) {
				replay_demo_t demo = walking_run( );
				demo.m_on_ground.assign( 700, true );
				body_item_t item{ };
				item.m_kind    = kind;
				item.m_verdict = body_verdict_t::required;
				item.m_tick    = from;
				item.m_until   = to;
				demo.m_items.push_back( item );

				return demo;
			};

			// the game is as world makes it from the start, and as block does from 650.
			const auto stands = [ & ]( replay_demo_t demo, body_reason_t reason, auto world, auto block, auto free ) {
				auto rig                 = std::make_unique< hold_rig_t >( std::move( demo ) );
				rig->m_runner.m_known    = true;
				rig->m_runner.m_position = { 1000.0f, 1000.0f, 1000.0f };
				world( *rig );
				bool ok = rig->m_replay.start( 1000 ) && on_time( *rig, 1000, 1049 );
				block( *rig );
				rig->follow( 1050, 1150 );
				ok = ok && rig->m_replay.track( ) == 650.0 && rig->m_replay.stand( ) == reason &&
				     rig->m_replay.stood( ) > 90 && rig->command( 1151 ).m_forward == 0.0f;
				free( *rig );
				rig->follow( 1151, 1151 );
				ok = ok && rig->m_replay.stand( ) == body_reason_t::none && rig->command( 1152 ).m_forward == 1.0f;
				rig->follow( 1152, 1152 );

				ok = ok && rig->m_replay.track( ) > 650.0;
				if( !ok )
					std::printf( "    clock body: %s fails (%s, track %.2f)\n", body_reason_name( reason ),
					             body_reason_name( rig->m_replay.stand( ) ), rig->m_replay.track( ) );

				return ok;
			};

			const auto nothing = []( hold_rig_t& ) {};

			// nothing its path needs before its end.
			const replay_demo_t walk = run( body_item_kind_t::floor, 699, 699 );

			const bool runner = stands(
			    walk, body_reason_t::runner, nothing, []( hold_rig_t& rig ) { rig.m_in_way = 2; },
			    []( hold_rig_t& rig ) { rig.m_in_way = -1; } );
			const bool bridge = stands(
			    walk, body_reason_t::bridge, nothing,
			    []( hold_rig_t& rig ) {
				    rig.m_entities[ 9 ].m_class = "projected_wall_entity";
				    rig.m_in_way                = 9;
				    rig.m_replay.portal( { } );  // a placed portal has them looked for at once
			    },
			    []( hold_rig_t& rig ) { rig.m_in_way = -1; } );
			const bool floor = stands(
			    run( body_item_kind_t::floor, 651, 699 ), body_reason_t::floor, nothing,
			    []( hold_rig_t& rig ) { rig.m_floor = false; }, []( hold_rig_t& rig ) { rig.m_floor = true; } );

			// the door is as the run's partner went past it once it is 1; the
			// part of it that collides is in the way until then, on the step or
			// before a jump.
			replay_demo_t door = run( body_item_kind_t::gate, 651, 680 );
			door.m_gates.push_back( link_at( link_kind_t::gate, link_side_t::wait ).m_gates[ 0 ] );
			demos::gate_change_t change{ };
			copy_text( change.m_name, "door" );
			change.m_kind   = gate_kind_t::door;
			change.m_prop   = gate_prop_t::sequence;
			change.m_value  = 1;
			change.m_entity = 5;
			change.m_tick   = 651;
			door.m_gate_changes.push_back( change );
			door.m_items[ 0 ].m_gates[ 0 ] = 0;
			door.m_items[ 0 ].m_state      = 0;
			const auto shut                = []( hold_rig_t& rig ) {
                door_world( rig, 0 );
                rig.m_entities[ 6 ].m_class = "phys_bone_follower";
                rig.m_in_way                = 6;
			};

			const auto open = []( hold_rig_t& rig ) {
				rig.m_value  = 1;
				rig.m_in_way = -1;
			};

			const bool leaf = stands( door, body_reason_t::door, shut, nothing, open );

			for( std::size_t tick = 651; tick < 690; ++tick )
				door.m_on_ground[ tick ] = false;

			door.m_flights.push_back( { 650, 690, 0, 1 } );
			const bool jump = stands( door, body_reason_t::door, shut, nothing, open );

			// without a sweep there is no body: the run on its own time.
			hold_rig_t without( door );
			without.m_trace  = false;
			const bool exact = without.m_replay.start( 1000 ) && without.m_replay.exact( ) &&
			                   on_time( without, 1000, 1080 );

			return runner && bridge && floor && leaf && jump && exact;
		}

		// a track tick's command is given once: when the second step of two run in
		// one frame fails after our game ran both, its shot isn't fired again as
		// the partner goes on; a loaded clock fires it again. a step that was
		// free as its command was given is taken.
		bool test_clock_command_once( ) {
			using namespace recorded_partner;
			bool ok = true;

			for( const std::int32_t frame : { 1, 2 } ) {
				replay_demo_t demo = walking_run( );
				demo.m_on_ground.assign( 700, true );
				const std::int32_t shot = 654 + frame;  // the last step of the frame

				for( demos::demo_usercmd_t& command : demo.m_commands )
					command.m_command.m_buttons = command.m_tick == shot ? button_attack : 0u;

				body_item_t floor{ };
				floor.m_kind  = body_item_kind_t::floor;
				floor.m_tick  = shot;
				floor.m_until = 699;
				demo.m_items.push_back( floor );
				hold_rig_t rig( demo );
				rig.m_replay.start( 1000 );
				rig.follow( 1000, 1054 );
				clock_save_t save;
				rig.m_replay.save_clock( save );
				const auto fires = [ & ]( std::int32_t tick ) {
					return ( rig.command( tick ).m_buttons & button_attack ) != 0;
				};

				const auto play = [ & ] {
					bool fired = false;

					for( std::int32_t tick = 1055; tick <= 1054 + frame; ++tick )
						fired = fires( tick );

					return fired && fires( 1054 + frame );  // the engine asks twice for one tick
				};

				const bool first = play( );
				rig.m_floor      = false;
				rig.follow( 1054 + frame, 1054 + frame );
				const bool stood = rig.m_replay.track( ) == 655.0 && rig.m_replay.stand( ) == body_reason_t::floor;
				rig.m_floor      = true;
				bool again       = false;

				for( std::int32_t tick = 1055 + frame; tick < 1070; ++tick ) {
					again = again || fires( tick );
					rig.follow( tick, tick );
				}

				const bool went = rig.m_replay.track( ) > 660.0 && rig.command( 1070 ).m_forward == 1.0f;
				rig.m_replay.load_clock( save );
				rig.follow( 1054, 1054 );

				const bool loaded = play( );
				if( !( first && stood && !again && went && loaded ) )
					std::printf( "    clock command once (%d a frame): first %d stood %d again %d went %d loaded %d\n",
					             frame, first, stood, again, went, loaded );

				ok = ok && first && stood && !again && went && loaded;
			}

			// its own shot on that tick may move its pair before the step is played
			// (Bridge Gels).
			const vector_t entry{ 55.0f, 0.0f, 50.0f }, exit{ 500.0f, 0.0f, 50.0f };
			replay_demo_t  demo = walking_run( );
			demo.m_on_ground.assign( 700, true );
			demo.m_gates                 = { named( "blue portal 1", gate_kind_t::portal ),
			                                 named( "blue portal 2", gate_kind_t::portal ) };
			demo.m_gates[ 0 ].m_position = entry;
			demo.m_gates[ 1 ].m_position = exit;
			body_item_t trip{ };
			trip.m_kind = body_item_kind_t::trip;
			trip.m_tick = trip.m_until = 655;
			trip.m_gates[ 0 ]          = 0;
			trip.m_gates[ 1 ]          = 1;
			demo.m_items.push_back( trip );
			const auto tick_655 = [ & ]( std::int32_t gone ) {
				hold_rig_t rig( demo );
				portal_world( rig, entry, exit, true );
				rig.m_replay.start( 1000 );
				rig.follow( 1000, gone );
				rig.m_entities[ 20 ].m_placed = rig.m_entities[ 21 ].m_placed = false;
				rig.follow( gone + 1, 1060 );

				return rig.m_replay.track( );
			};

			const bool goes = tick_655( 1054 ) == 660.0 && tick_655( 1053 ) == 654.0;
			if( !goes )
				std::printf( "    clock command once: with its pair gone %.2f, before %.2f\n", tick_655( 1054 ),
				             tick_655( 1053 ) );

			return ok && goes;
		}

		// nothing on the per tick path allocates: 1000 ticks standing at a link and
		// two ties, read in our game.
		bool test_clock_no_allocation( ) {
			using namespace recorded_partner;
			replay_demo_t demo =
			    tied_run( { tie_at( thing_kind_t::funnel, 650, 610 ), tie_at( thing_kind_t::bridge, 650, 610 ) } );
			demo.m_links = { link_at( link_kind_t::gate, link_side_t::wait ) };
			hold_rig_t rig( demo );
			door_world( rig, 0 );
			rig.m_entities[ 2 ].m_class = "player";
			rig.set( 2, "m_PortalLocal.m_hTractorBeam", 41 );
			rig.set( 2, "m_hGroundEntity", 0 );
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1150 );
			player_command_t  command{ };
			const std::size_t before = allocations( );

			for( std::int32_t tick = 1151; tick <= 2150; ++tick ) {
				rig.follow( tick, tick );
				rig.m_source( rig.m_source_context, tick + 1, command );
			}

			const std::size_t made = allocations( ) - before;
			if( made != 0 || rig.m_replay.track( ) != 650.0 )
				std::printf( "    clock no allocation: %zu allocations, track %.2f\n", made, rig.m_replay.track( ) );

			return made == 0 && rig.m_replay.track( ) == 650.0;
		}

		constexpr test_t tests[]{
		    { "partner clock on time", test_clock_on_time },
		    { "partner clock unfree link", test_clock_unfree },
		    { "partner clock aging link", test_clock_aging },
		    { "partner clock falls", test_clock_falls },
		    { "partner clock brush", test_clock_brush },
		    { "partner clock landing", test_clock_landing },
		    { "partner clock not off yet", test_clock_not_off_yet },
		    { "partner clock floor goes", test_clock_floor_goes },
		    { "partner clock fell savestate", test_clock_fell_savestate },
		    { "partner clock aside", test_clock_aside },
		    { "partner clock no damage", test_clock_no_damage },
		    { "partner clock free links", test_clock_free },
		    { "partner clock tie touches", test_clock_tie_touches },
		    { "partner place clear", test_place_clear },
		    { "partner spares portals", test_spares_portals },
		    { "partner clock tie portals beside", test_clock_tie_portals_beside },
		    { "partner clock tie keep", test_clock_tie_keep },
		    { "partner clock tie loitering", test_clock_tie_loitering },
		    { "partner clock tie hands over", test_clock_tie_hands_over },
		    { "partner clock gate wait", test_clock_gate_wait },
		    { "partner clock link kinds", test_clock_link_kinds },
		    { "partner clock savestates", test_clock_savestates },
		    { "partner clock exact", test_clock_exact },
		    { "partner clock body", test_clock_body },
		    { "partner clock command once", test_clock_command_once },
		    { "partner clock no allocation", test_clock_no_allocation },
		    { "partner clock laser phase", test_clock_laser_phase },
		    { "partner gates world record laser strikes", test_world_record_laser_strikes },
		    { "partner gates door changes", test_door_changes },
		    { "partner gates fizzlers and movers", test_fizzler_and_mover },
		    { "partner gates portals", test_portals },
		    { "partner gates portal on a panel", test_portal_on_panel },
		    { "partner gates on a parent", test_gate_on_parent },
		    { "partner press on a parent", test_press_on_parent },
		    { "partner press tapped", test_press_tapped },
		    { "partner gates merge and doors", test_merge_and_doors },
		    { "partner gates built demo", test_built_demo },
		    { "partner gates world record demos", test_world_record_demos },
		    { "partner gates through a portal", test_through_portal },
		    { "partner gates outcome commands", test_outcome_commands },
		    { "partner gates world record outcomes", test_world_record_outcomes },
		    { "partner gates use through portals", test_use_through_portals },
		    { "partner gates fling crushers outcomes", test_fling_crushers_outcomes },
		    { "partner gates portal fallback", test_portal_fallback },
		    { "partner gates bridge testing ball", test_bridge_testing_ball },
		    { "partner gates portal serves", test_portal_serves },
		    { "partner gates shot waits", test_shot_waits },
		    { "partner jump ticks", test_jump_ticks },
		    { "partner press ticks", test_press_ticks },
		    { "partner falls", test_falls },
		    { "partner clock starts later", test_starts_later },
		    { "partner gates ball flight", test_ball_flight },
		    { "partner gates press together", test_press_together },
		    { "partner gates pickup comes later", test_pickup_comes_later },
		    { "partner gates held object presses", test_held_object_presses },
		    { "partner gates uses ours", test_uses_ours },
		};
	}

	// partner clock and gate tests go here, in this file only.
	test_table_t partner_clock_tests( ) noexcept {
		return make_table( tests );
	}
}
