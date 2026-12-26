#include "demo_files/demo_entities.h"
#include "demo_files/demo_gates.h"
#include "demo_files/demo_presses.h"
#include "partner_gates_support.h"
#include "recorded_partner/falls.h"
#include "recorded_partner/press_ticks.h"
#include "recorded_partner/replay.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "user_data.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace p2sr::tests {
	namespace {
		using recorded_partner::starts_later;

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
				prop.m_type = sdk::DPT_String;
				prop.m_name = name;
				demos::prop_value_t value{ };
				copy_text( value.m_text, text );
				m_tracker.prop( entity, class_name, prop, value, baseline );
			}

			void origin( std::int32_t entity, const char* class_name, const vector_t& at,
			             const char* name = "m_vecOrigin" ) {
				demos::send_prop_t prop{ };
				prop.m_type = sdk::DPT_Vector;
				prop.m_name = name;
				demos::prop_value_t value{ };
				value.m_vector = at;
				m_tracker.prop( entity, class_name, prop, value, false );
			}

			void packet( std::int32_t tick ) {
				m_tracker.packet( tick, m_seen, m_changes );
			}
		};

		std::size_t count_gates( const std::vector< gate_t >& gates, const char* name ) {
			std::size_t count{ };

			for( const gate_t& gate : gates )
				count += std::strcmp( gate.m_name, name ) == 0 ? 1 : 0;

			return count;
		}

		bool near_tick( std::int32_t tick, std::int32_t expected, std::int32_t slack = 2 ) {
			return tick >= expected - slack && tick <= expected + slack;
		}

		// a door's first value is no change and a later one is; the class baseline it gets on
		// coming back into view is passed over (stale name and sequence); a float is rounded.
		bool test_door_changes( ) {
			feed_t      feed;
			const char* door = "CDynamicProp";

			// a door's first values, its class's baseline before them.
			feed.text( 30, door, "m_iName", "", true );
			feed.prop( 30, door, "m_nSequence", sdk::DPT_Int, 2, 0.0f, true );
			feed.text( 30, door, "m_iName", "airlock_1-door1-upper_panel_1" );
			feed.prop( 30, door, "m_nSequence", sdk::DPT_Int, 3 );
			feed.prop( 30, door, "m_flPlaybackRate", sdk::DPT_Float, 0, 0.0f );
			feed.origin( 30, door, { -704.0f, 32.0f, -448.0f } );
			feed.packet( 100 );
			const bool first = feed.m_changes.empty( );

			// its sequence changes, it comes back into view, the value is sent again
			// and its playback rate changes.
			feed.prop( 30, door, "m_nSequence", sdk::DPT_Int, 1 );
			feed.packet( 110 );
			feed.text( 30, door, "m_iName", "", true );
			feed.prop( 30, door, "m_nSequence", sdk::DPT_Int, 2, 0.0f, true );
			feed.packet( 150 );
			feed.prop( 30, door, "m_nSequence", sdk::DPT_Int, 1 );
			feed.packet( 160 );
			feed.prop( 30, door, "m_flPlaybackRate", sdk::DPT_Float, 0, 0.9f );
			feed.packet( 170 );

			// only the sequence and the rate are changes.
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
			feed.prop( 30, "CBaseAnimating", "m_nSequence", sdk::DPT_Int, 4 );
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

			// two fizzlers, one named only by its baseline, and a mover.
			feed.text( 40, fizzler, "m_iName", "crusher_1_fizzler", true );
			feed.prop( 40, fizzler, "m_bDisabled", sdk::DPT_Int, 1, 0.0f, true );
			feed.text( 40, fizzler, "m_iName", "" );
			feed.prop( 40, fizzler, "m_bDisabled", sdk::DPT_Int, 0 );
			feed.text( 41, fizzler, "m_iName", "fizzler_2" );
			feed.prop( 41, fizzler, "m_bDisabled", sdk::DPT_Int, 0 );
			feed.text( 42, "CFuncMoveLinear", "m_iName", "move_stairs1" );
			feed.prop( 42, "CFuncMoveLinear", "m_movementType", sdk::DPT_Int, 0 );
			feed.packet( 200 );

			// off, one on again, and the mover starts and stops.
			feed.prop( 40, fizzler, "m_bDisabled", sdk::DPT_Int, 1 );
			feed.prop( 41, fizzler, "m_bDisabled", sdk::DPT_Int, 1 );
			feed.packet( 210 );
			feed.prop( 41, fizzler, "m_bDisabled", sdk::DPT_Int, 0 );
			feed.prop( 42, "CFuncMoveLinear", "m_movementType", sdk::DPT_Int, 1 );
			feed.packet( 220 );
			feed.prop( 42, "CFuncMoveLinear", "m_movementType", sdk::DPT_Int, 0 );
			feed.packet( 250 );

			// only the named fizzler and the mover are gates.
			const std::vector< gate_t > gates  = demos::gates_from( feed.m_changes );
			const gate_t*               fizz   = find_gate( gates, "fizzler_2" );
			const gate_t*               stairs = find_gate( gates, "move_stairs1" );

			const bool passed = feed.m_changes.size( ) == 4 && gates.size( ) == 2 && fizz &&
			                    fizz->m_kind == gate_kind_t::fizzler && fizz->m_open == 210 && fizz->m_close == 220 &&
			                    stairs && stairs->m_kind == gate_kind_t::mover && stairs->m_open == 220 &&
			                    stairs->m_close == 250 && !find_gate( gates, "crusher_1_fizzler" ) &&
			                    !find_gate( gates, "" );
			if( !passed )
				std::printf( "    fizzler and mover: %zu changes, %zu gates\n", feed.m_changes.size( ), gates.size( ) );

			return passed;
		}

		// a portal placed, placed again elsewhere while up, and gone: each
		// placement is a gate of whose portal it is, closed by the next.
		bool test_portals( ) {
			feed_t      feed;
			const char* portal = "CProp_Portal";
			const auto  handle = []( std::int64_t index ) { return index | ( std::int64_t{ 5 } << sdk::MAX_EDICT_BITS ); };

			// a portal not up yet.
			feed.prop( 50, portal, "m_bActivated", sdk::DPT_Int, 0 );
			feed.prop( 50, portal, "m_bIsPortal2", sdk::DPT_Int, 1 );
			feed.prop( 50, portal, "m_hFiredByPlayer", sdk::DPT_Int, static_cast< std::int64_t >( sdk::INVALID_NETWORKED_EHANDLE_VALUE ) );
			feed.packet( 300 );

			// placed, nudged, placed elsewhere and gone.
			feed.prop( 50, portal, "m_bActivated", sdk::DPT_Int, 1 );
			feed.prop( 50, portal, "m_hFiredByPlayer", sdk::DPT_Int, handle( 2 ) );
			feed.origin( 50, portal, { 10.0f, 20.0f, 30.0f } );
			feed.packet( 310 );
			feed.origin( 50, portal, { 10.5f, 20.0f, 30.0f } );  // not moved: within a unit
			feed.packet( 320 );
			feed.origin( 50, portal, { 400.0f, 20.0f, 30.0f } );
			feed.packet( 330 );
			feed.prop( 50, portal, "m_bActivated", sdk::DPT_Int, 0 );
			feed.packet( 340 );

			// two placements are two gates.
			const std::vector< gate_t > gates  = demos::gates_from( feed.m_changes );
			const gate_t*               first  = find_gate( gates, "orange portal 2" );
			const gate_t*               second = find_gate( gates, "orange portal 2", 1 );

			const bool passed = feed.m_changes.size( ) == 3 && gates.size( ) == 2 && first && first->m_open == 310 &&
			                    first->m_close == 330 && first->m_owner == 2 && first->m_position.m_x == 10.0f && second &&
			                    second->m_open == 330 && second->m_close == 340 && second->m_position.m_x == 400.0f &&
			                    second->m_kind == gate_kind_t::portal;
			if( !passed )
				std::printf( "    portals: %zu changes, %zu gates\n", feed.m_changes.size( ), gates.size( ) );

			return passed;
		}

		// a portal on a panel: its origin and rotation are from the
		// panel, its place and facing in the world come apart. off the panel
		// again it isn't placed anew.
		bool test_portal_on_panel( ) {
			feed_t         feed;
			const char*    portal = "CProp_Portal";
			const vector_t place{ -1661.0f, 384.0f, 355.0f };

			// placed on a panel, then its origin from the panel changes.
			feed.prop( 50, portal, "m_bActivated", sdk::DPT_Int, 0 );
			feed.packet( 300 );
			feed.prop( 50, portal, "m_bActivated", sdk::DPT_Int, 1 );
			feed.origin( 50, portal, { -0.5f, 0.0f, 3.0f } );
			feed.origin( 50, portal, place, "m_ptOrigin" );
			feed.origin( 50, portal, { 0.0f, -90.0f, 0.0f }, "m_qAbsAngle" );
			feed.origin( 50, portal, { 0.0f, 180.0f, 0.0f }, "m_angRotation" );
			feed.packet( 310 );
			feed.origin( 50, portal, { -1661.0f, 384.0f, 350.0f } );
			feed.packet( 320 );

			// one gate, at its place in the world.
			const std::vector< gate_t > gates = demos::gates_from( feed.m_changes );

			const bool passed = gates.size( ) == 1 && gates[ 0 ].m_position.m_x == place.m_x &&
			                    gates[ 0 ].m_position.m_y == place.m_y && gates[ 0 ].m_position.m_z == place.m_z &&
			                    gates[ 0 ].m_angles.m_y == -90.0f;
			if( !passed )
				std::printf( "    portal on a panel: %zu gates\n", gates.size( ) );

			return passed;
		}

		// a fizzler on a moving parent, disabled.
		void add_child_gate( feed_t& feed, std::int32_t entity, const char* name, std::int32_t parent,
		                     std::int64_t attachment ) {
			const char* fizzler = "CTriggerPortalCleanser";
			feed.text( entity, fizzler, "m_iName", name );
			feed.prop( entity, fizzler, "m_bDisabled", sdk::DPT_Int, 1 );
			feed.origin( entity, fizzler, { 192.0f, 0.0f, -4.0f } );
			feed.prop( entity, fizzler, "moveparent", sdk::DPT_Int, parent );
			feed.prop( entity, fizzler, "m_iParentAttachment", sdk::DPT_Int, attachment );
		}

		// the three children off and on again, so each has a change at tick.
		void toggle_child_gates( feed_t& feed, std::int32_t tick ) {
			const char* fizzler = "CTriggerPortalCleanser";

			for( const std::int32_t entity : { 9, 10, 11 } )
				feed.prop( entity, fizzler, "m_bDisabled", sdk::DPT_Int, 0 );

			feed.packet( tick - 5 );

			for( const std::int32_t entity : { 9, 10, 11 } )
				feed.prop( entity, fizzler, "m_bDisabled", sdk::DPT_Int, 1 );

			feed.packet( tick );
		}

		// is the nth gate of this name at place? says where it is when not.
		bool gate_at( const std::vector< gate_t >& gates, const char* name, std::size_t nth, const vector_t& place ) {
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
		}

		// gates on a moving parent: their origin and rotation are from
		// it, so they are where it is at each change, through its own parent
		// too. on a model's attachment the place isn't known.
		bool test_gate_on_parent( ) {
			feed_t      feed;
			const char* mover = "CFuncMoveLinear";

			// the children come before their parents, which are turned 90 to the left.
			add_child_gate( feed, 9, "on_mover", 98, 0 );
			add_child_gate( feed, 10, "on_both", 99, 0 );
			add_child_gate( feed, 11, "on_arm", 98, 1 );
			feed.origin( 98, mover, { 576.0f, 640.0f, 384.0f } );
			feed.origin( 98, mover, { 0.0f, 90.0f, 0.0f }, "m_angRotation" );
			feed.prop( 98, mover, "moveparent", sdk::DPT_Int, sdk::INVALID_NETWORKED_EHANDLE_VALUE );
			feed.origin( 99, mover, { 0.0f, 10.0f, 0.0f } );
			feed.origin( 99, mover, { 0.0f, 90.0f, 0.0f }, "m_angRotation" );
			feed.prop( 99, mover, "moveparent", sdk::DPT_Int, 98 );
			feed.packet( 100 );

			// they change, the first parent moves down, and they change again.
			toggle_child_gates( feed, 110 );
			feed.origin( 98, mover, { 576.0f, 640.0f, 314.0f } );
			toggle_child_gates( feed, 120 );

			// each change is where the parents put it then; on an attachment, nowhere.
			const std::vector< gate_t > gates = demos::gates_from( feed.m_changes );

			bool passed = gate_at( gates, "on_mover", 0, { 576.0f, 832.0f, 380.0f } );
			passed      = gate_at( gates, "on_mover", 1, { 576.0f, 832.0f, 310.0f } ) && passed;
			passed      = gate_at( gates, "on_both", 0, { 374.0f, 640.0f, 380.0f } ) && passed;
			passed      = gate_at( gates, "on_both", 1, { 374.0f, 640.0f, 310.0f } ) && passed;

			return gate_at( gates, "on_arm", 0, { } ) && passed;
		}

		// one int or vector prop of an entity, fed to a PressTracker.
		void send_press_prop( demos::PressTracker& tracker, std::int32_t entity, const char* class_name,
		                      const char* name, std::int64_t integer, const vector_t& vector = { } ) {
			demos::send_prop_t prop{ };
			prop.m_name = name;
			demos::prop_value_t value{ };
			value.m_integer = integer;
			value.m_vector  = vector;
			tracker.prop( entity, class_name, prop, value, false );
		}

		// one packet of floor button 64: its animation and how often that was started.
		void button_packet( demos::PressTracker& tracker, std::vector< demos::press_change_t >& changes,
		                    std::int32_t tick, std::int64_t sequence, std::int64_t started ) {
			send_press_prop( tracker, 64, "CPropFloorButton", "m_nSequence", sequence );
			send_press_prop( tracker, 64, "CPropFloorButton", "m_nNewSequenceParity", started );
			tracker.packet( tick, changes );
		}

		// a button on a moving parent (Infinifling Train's claw_1):
		// pressed where its parent is by then.
		bool test_press_on_parent( ) {
			demos::PressTracker                  tracker;
			std::vector< demos::press_change_t > changes;
			// the button on its claw, then the claw lower as the button goes down.
			send_press_prop( tracker, 9, "CDynamicProp", "m_vecOrigin", 0, { 0.0f, -2.0f, -4.0f } );
			send_press_prop( tracker, 9, "CDynamicProp", "moveparent", 98 );
			send_press_prop( tracker, 9, "CDynamicProp", "m_nSequence", 1 );
			send_press_prop( tracker, 98, "CFuncMoveLinear", "m_vecOrigin", 0, { 1088.0f, -1218.0f, 560.0f } );
			tracker.packet( 100, changes );
			send_press_prop( tracker, 98, "CFuncMoveLinear", "m_vecOrigin", 0, { 1088.0f, -1218.0f, 680.0f } );
			send_press_prop( tracker, 9, "CDynamicProp", "m_nSequence", 2 );
			tracker.packet( 110, changes );

			return changes.size( ) == 1 && changes[ 0 ].m_down && changes[ 0 ].m_position.m_x == 1088.0f &&
			       changes[ 0 ].m_position.m_y == -1220.0f && changes[ 0 ].m_position.m_z == 676.0f;
		}

		// a floor button tapped between two packets (Team Retrieval's button1):
		// the same animation, started twice.
		bool test_press_tapped( ) {
			demos::PressTracker                  tracker;
			std::vector< demos::press_change_t > changes;
			// the same animation, started again between two packets.
			button_packet( tracker, changes, 100, 1, 7 );
			button_packet( tracker, changes, 110, 1, 1 );
			const bool tapped = changes.size( ) == 2 && changes[ 0 ].m_down && !changes[ 1 ].m_down &&
			                    changes[ 0 ].m_tick == 110 && changes[ 1 ].m_tick == 110;

			// then the other animation.
			button_packet( tracker, changes, 120, 2, 2 );

			return tapped && changes.size( ) == 3 && changes[ 2 ].m_down;
		}

		// both demos' changes: the same one within gate_merge_ticks is one, at the earlier tick and seen by both; one
		// demo's alone stays. a door's panels are one gate in their middle, opened by the first and closed by the
		// first to close.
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
			add_frame( demo, sdk::dem_stop, 200 );
			std::vector< gate_change_t > changes;

			const bool read = demos::read_gate_changes( demo.data( ), demo.size( ), demos::seen_by_blue, changes ) &&
			                  changes.empty( );

			std::vector< std::uint8_t > broken = demo_bytes( "mp_coop_doors", 200 );
			add_coop_start( broken, 1 );
			add_frame( broken, sdk::dem_packet, 100 );
			add_int( broken, 1000 );  // a packet longer than the file
			const bool refused = !demos::read_gate_changes( broken.data( ), broken.size( ), demos::seen_by_blue,
			                                                changes );

			if( !( read && refused ) )
				std::printf( "    built demo: read %d refused %d\n", read, refused );

			return read && refused;
		}

		// says every gate read from a demo.
		void print_gates( const replay_demo_t& demo ) {
			std::printf( "    %s gates (run start %d):\n", demo.m_map, demo.m_run_start );

			for( const gate_t& gate : demo.m_gates )
				std::printf( "      %s %s open %d close %d at %.0f %.0f %.0f owner %d seen %d\n",
				             demos::gate_kind_name( gate.m_kind ), gate.m_name, gate.m_open, gate.m_close,
				             static_cast< double >( gate.m_position.m_x ), static_cast< double >( gate.m_position.m_y ),
				             static_cast< double >( gate.m_position.m_z ), gate.m_owner, gate.m_seen );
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
			replay_demo_t                lasers;
			const bool                   lasers_read = replay_of( folder, "67591", "67590", 1, lasers );
			const std::vector< gate_t >& gates       = lasers.m_gates;
			const gate_t*                door1       = find_gate( gates, "airlock_1-door1" );
			const gate_t*                door2       = find_gate( gates, "airlock_1-door2" );
			const gate_t*                exit        = find_gate( gates, "@exit_door" );
			const gate_t*                stairs      = find_gate( gates, "move_stairs1" );
			const gate_t*                blue1       = find_gate( gates, "blue portal 1" );
			const gate_t*                blue2       = find_gate( gates, "blue portal 2" );
			const gate_t*                orange1     = find_gate( gates, "orange portal 1" );
			const std::uint8_t           both        = demos::seen_by_blue | demos::seen_by_orange;
			const bool                   lasers_hold = lasers_read && lasers.m_run_start == 321 && door1 &&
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
			replay_demo_t crusher;
			const bool    crusher_read = replay_of( folder, "156179", "156180", 1, crusher );
			const gate_t* crusher_exit = find_gate( crusher.m_gates, "@exit_door" );

			const bool crusher_holds = crusher_read && crusher.m_run_start == 384 && crusher_exit &&
			                           crusher_exit->m_open == 885 && crusher_exit->m_open - crusher.m_run_start == 501 &&
			                           crusher_exit->m_seen == both && count_gates( crusher.m_gates, "@exit_door" ) == 1 &&
			                           find_gate( crusher.m_gates, "orange portal 1" ) &&
			                           !find_gate( crusher.m_gates, "blue portal 1" );
			if( !( lasers_hold && crusher_holds ) ) {
				print_gates( lasers );
				print_gates( crusher );
			}

			return lasers_hold && crusher_holds;
		}

		// the run of a level still to start (held until the recorded one's tick): the
		// player stands there with none of its commands, then plays from its first.
		bool test_starts_later( ) {
			hold_rig_t rig;
			rig.m_replay.start( starts_later );

			// held: ticks go by and the player only stands.
			rig.follow( 900, 999 );
			const player_command_t before = rig.command( 1000 );
			const bool             stands = rig.m_placements == 0 && !rig.m_moved && rig.m_signals.empty( ) &&
			                    before.m_forward == 0.0f && before.m_buttons == 0;

			// the timer starts and the run plays from its first tick.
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

			// and plays from there.
			held.m_replay.timer_started( 600 );
			held.follow( 600, 610 );
			const bool on = held.m_replay.track( ) == 610.0 && held.m_placements > 0;
			if( !( stands && plays && waits && on ) )
				std::printf( "    starts later: stands %d, plays %d from %.1f; waits %d, on %d\n", stands, plays,
				             rig.m_replay.track( ), waits, on );

			return stands && plays && waits && on;
		}

		constexpr test_t tests[]{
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
		    { "partner clock starts later", test_starts_later },
		};
	}

	// partner gate tests go here, in this file only.
	test_table_t partner_gates_tests( ) noexcept {
		return make_table( tests );
	}
}
