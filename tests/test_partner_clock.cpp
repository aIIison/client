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

// the partner's clock (docs/recorded_partner.md): the links
// played against our game, Exact playback and savestates; and the run's gates, portals and outcomes read
// from its demos.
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

		using recorded_partner::apart;
		using recorded_partner::body_half;
		using recorded_partner::body_item_kind_t;
		using recorded_partner::body_item_t;
		using recorded_partner::body_reason_t;
		using recorded_partner::body_verdict_t;
		using recorded_partner::clock_save_t;
		using recorded_partner::close_portal_command;
		using recorded_partner::deliver_command;
		using recorded_partner::eye_height;
		using recorded_partner::facing;
		using recorded_partner::fall_tick;
		using recorded_partner::falls_from;
		using recorded_partner::flight_start;
		using recorded_partner::follow_t;
		using recorded_partner::going_into;
		using recorded_partner::laser_think_ticks;
		using recorded_partner::link_kind_t;
		using recorded_partner::link_side_t;
		using recorded_partner::link_state_t;
		using recorded_partner::link_t;
		using recorded_partner::linked_portal;
		using recorded_partner::match_reach;
		using recorded_partner::misplaced;
		using recorded_partner::outcome_early;
		using recorded_partner::outcome_kind_t;
		using recorded_partner::outcome_late;
		using recorded_partner::outcomes_from;
		using recorded_partner::own_portal_t;
		using recorded_partner::partner_drop_t;
		using recorded_partner::partner_fall_t;
		using recorded_partner::partner_held_t;
		using recorded_partner::partner_outcome_t;
		using recorded_partner::partner_signal_t;
		using recorded_partner::path_at;
		using recorded_partner::path_t;
		using recorded_partner::place_clear;
		using recorded_partner::place_portal_command;
		using recorded_partner::player_height;
		using recorded_partner::player_script;
		using recorded_partner::portal_fallback;
		using recorded_partner::portal_fallback_t;
		using recorded_partner::portal_lands;
		using recorded_partner::portal_owner;
		using recorded_partner::press_command;
		using recorded_partner::press_pair_t;
		using recorded_partner::press_pairs;
		using recorded_partner::read_replay;
		using recorded_partner::relay_command;
		using recorded_partner::relay_heard;
		using recorded_partner::Replay;
		using recorded_partner::replay_demo_t;
		using recorded_partner::replay_sources_t;
		using recorded_partner::serves;
		using recorded_partner::share_gates;
		using recorded_partner::share_outcomes;
		using recorded_partner::share_timer;
		using recorded_partner::shot_wait_most;
		using recorded_partner::starts_later;
		using recorded_partner::strikes_on_held;
		using recorded_partner::take_presses;
		using recorded_partner::thing_kind_t;
		using recorded_partner::tie_kind_t;
		using recorded_partner::tie_t;
		using recorded_partner::time_presses;
		using recorded_partner::use_distance;
		using recorded_partner::view_apart;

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

		// a door's first value is no change and a later one is; the class baseline it gets on
		// coming back into view is passed over (stale name and sequence); a float is rounded.
		bool test_door_changes( ) {
			feed_t      feed;
			const char* door = "CDynamicProp";

			// a door's first values, its class's baseline before them.
			feed.text( 30, door, "m_iName", "", true );
			feed.prop( 30, door, "m_nSequence", demos::prop_int, 2, 0.0f, true );
			feed.text( 30, door, "m_iName", "airlock_1-door1-upper_panel_1" );
			feed.prop( 30, door, "m_nSequence", demos::prop_int, 3 );
			feed.prop( 30, door, "m_flPlaybackRate", demos::prop_float, 0, 0.0f );
			feed.origin( 30, door, { -704.0f, 32.0f, -448.0f } );
			feed.packet( 100 );
			const bool first = feed.m_changes.empty( );

			// its sequence changes, it comes back into view, the value is sent again
			// and its playback rate changes.
			feed.prop( 30, door, "m_nSequence", demos::prop_int, 1 );
			feed.packet( 110 );
			feed.text( 30, door, "m_iName", "", true );
			feed.prop( 30, door, "m_nSequence", demos::prop_int, 2, 0.0f, true );
			feed.packet( 150 );
			feed.prop( 30, door, "m_nSequence", demos::prop_int, 1 );
			feed.packet( 160 );
			feed.prop( 30, door, "m_flPlaybackRate", demos::prop_float, 0, 0.9f );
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

			// two fizzlers, one named only by its baseline, and a mover.
			feed.text( 40, fizzler, "m_iName", "crusher_1_fizzler", true );
			feed.prop( 40, fizzler, "m_bDisabled", demos::prop_int, 1, 0.0f, true );
			feed.text( 40, fizzler, "m_iName", "" );
			feed.prop( 40, fizzler, "m_bDisabled", demos::prop_int, 0 );
			feed.text( 41, fizzler, "m_iName", "fizzler_2" );
			feed.prop( 41, fizzler, "m_bDisabled", demos::prop_int, 0 );
			feed.text( 42, "CFuncMoveLinear", "m_iName", "move_stairs1" );
			feed.prop( 42, "CFuncMoveLinear", "m_movementType", demos::prop_int, 0 );
			feed.packet( 200 );

			// off, one on again, and the mover starts and stops.
			feed.prop( 40, fizzler, "m_bDisabled", demos::prop_int, 1 );
			feed.prop( 41, fizzler, "m_bDisabled", demos::prop_int, 1 );
			feed.packet( 210 );
			feed.prop( 41, fizzler, "m_bDisabled", demos::prop_int, 0 );
			feed.prop( 42, "CFuncMoveLinear", "m_movementType", demos::prop_int, 1 );
			feed.packet( 220 );
			feed.prop( 42, "CFuncMoveLinear", "m_movementType", demos::prop_int, 0 );
			feed.packet( 250 );

			// only the named fizzler and the mover are gates.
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

			// a portal not up yet.
			feed.prop( 50, portal, "m_bActivated", demos::prop_int, 0 );
			feed.prop( 50, portal, "m_bIsPortal2", demos::prop_int, 1 );
			feed.prop( 50, portal, "m_hFiredByPlayer", demos::prop_int,
			           static_cast< std::int64_t >( demos::no_handle ) );
			feed.packet( 300 );

			// placed, nudged, placed elsewhere and gone.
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

			// two placements are two gates.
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

		// a portal on a panel: its origin and rotation are from the
		// panel, its place and facing in the world come apart. off the panel
		// again it isn't placed anew.
		bool test_portal_on_panel( ) {
			feed_t         feed;
			const char*    portal = "CProp_Portal";
			const vector_t place{ -1661.0f, 384.0f, 355.0f };

			// placed on a panel, then its origin from the panel changes.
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

			// one gate, at its place in the world.
			const std::vector< gate_t > gates = demos::gates_from( feed.m_changes );

			const bool ok = gates.size( ) == 1 && gates[ 0 ].m_position.m_x == place.m_x &&
			                gates[ 0 ].m_position.m_y == place.m_y && gates[ 0 ].m_position.m_z == place.m_z &&
			                gates[ 0 ].m_angles.m_y == -90.0f;
			if( !ok )
				std::printf( "    portal on a panel: %zu gates\n", gates.size( ) );

			return ok;
		}

		// a fizzler on a moving parent, disabled.
		void add_child_gate( feed_t& feed, std::int32_t entity, const char* name, std::int32_t parent,
		                     std::int64_t attachment ) {
			const char* fizzler = "CTriggerPortalCleanser";
			feed.text( entity, fizzler, "m_iName", name );
			feed.prop( entity, fizzler, "m_bDisabled", demos::prop_int, 1 );
			feed.origin( entity, fizzler, { 192.0f, 0.0f, -4.0f } );
			feed.prop( entity, fizzler, "moveparent", demos::prop_int, parent );
			feed.prop( entity, fizzler, "m_iParentAttachment", demos::prop_int, attachment );
		}

		// the three children off and on again, so each has a change at tick.
		void toggle_child_gates( feed_t& feed, std::int32_t tick ) {
			const char* fizzler = "CTriggerPortalCleanser";

			for( const std::int32_t entity : { 9, 10, 11 } )
				feed.prop( entity, fizzler, "m_bDisabled", demos::prop_int, 0 );

			feed.packet( tick - 5 );

			for( const std::int32_t entity : { 9, 10, 11 } )
				feed.prop( entity, fizzler, "m_bDisabled", demos::prop_int, 1 );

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
			feed.prop( 98, mover, "moveparent", demos::prop_int, demos::no_handle );
			feed.origin( 99, mover, { 0.0f, 10.0f, 0.0f } );
			feed.origin( 99, mover, { 0.0f, 90.0f, 0.0f }, "m_angRotation" );
			feed.prop( 99, mover, "moveparent", demos::prop_int, 98 );
			feed.packet( 100 );

			// they change, the first parent moves down, and they change again.
			toggle_child_gates( feed, 110 );
			feed.origin( 98, mover, { 576.0f, 640.0f, 314.0f } );
			toggle_child_gates( feed, 120 );

			// each change is where the parents put it then; on an attachment, nowhere.
			const std::vector< gate_t > gates = demos::gates_from( feed.m_changes );

			bool ok = gate_at( gates, "on_mover", 0, { 576.0f, 832.0f, 380.0f } );
			ok      = gate_at( gates, "on_mover", 1, { 576.0f, 832.0f, 310.0f } ) && ok;
			ok      = gate_at( gates, "on_both", 0, { 374.0f, 640.0f, 380.0f } ) && ok;
			ok      = gate_at( gates, "on_both", 1, { 374.0f, 640.0f, 310.0f } ) && ok;

			return gate_at( gates, "on_arm", 0, { } ) && ok;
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

		// says every gate read from a demo.
		void print_gates( const replay_demo_t& demo ) {
			std::printf( "    %s gates (run start %d):\n", demo.m_map, demo.m_run_start );

			for( const gate_t& gate : demo.m_gates )
				std::printf( "      %s %s open %d close %d at %.0f %.0f %.0f owner %d seen %d\n",
				             demos::gate_kind_name( gate.m_kind ), gate.m_name, gate.m_open, gate.m_close,
				             static_cast< double >( gate.m_position.m_x ), static_cast< double >( gate.m_position.m_y ),
				             static_cast< double >( gate.m_position.m_z ), gate.m_owner, gate.m_seen );
		}

		// the board demos of the Lasers and Laser Crusher world records, from
		// the client's board download (its demo cache, board_<id>.dem) in the
		// folder P2SR_TEST_DEMOS names; skipped without it (CI has no board
		// demos, and none are committed).
		bool read_board_demo( const std::string& folder, const char* id, std::string& bytes ) {
			return read_file( folder + "/board_" + id + ".dem", bytes, 64u << 20 );
		}

		bool replay_of( const std::string& folder, const char* id, const char* other, std::int32_t slot,
		                replay_demo_t& demo ) {
			std::string bytes, other_bytes;

			if( !read_board_demo( folder, id, bytes ) || !read_board_demo( folder, other, other_bytes ) ||
			    !read_replay( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ), slot, 0, demo ) )
				return false;

			const auto* other_data = reinterpret_cast< const std::uint8_t* >( other_bytes.data( ) );
			share_timer( other_data, other_bytes.size( ), demo );

			if( !share_gates( other_data, other_bytes.size( ), demo ) ||
			    !share_outcomes( other_data, other_bytes.size( ), demo ) )
				return false;

			demos::robot_track_t partner, hosts;

			if( demo.m_lag > 0 &&
			    demos::read_robot_track( reinterpret_cast< const std::uint8_t* >( bytes.data( ) ), bytes.size( ),
			                             demo.m_robot, partner ) &&
			    demos::read_robot_track( other_data, other_bytes.size( ), demo.m_robot, hosts ) )
				demos::take_grounds( partner, hosts );

			time_presses( demo, partner );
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
			const bool                   lasers_ok   = lasers_read && lasers.m_run_start == 321 && door1 &&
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

			const bool crusher_ok = crusher_read && crusher.m_run_start == 384 && crusher_exit &&
			                        crusher_exit->m_open == 885 && crusher_exit->m_open - crusher.m_run_start == 501 &&
			                        crusher_exit->m_seen == both && count_gates( crusher.m_gates, "@exit_door" ) == 1 &&
			                        find_gate( crusher.m_gates, "orange portal 1" ) &&
			                        !find_gate( crusher.m_gates, "blue portal 1" );
			if( !( lasers_ok && crusher_ok ) ) {
				print_gates( lasers );
				print_gates( crusher );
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
		replay_demo_t walking_run( ) {
			replay_demo_t demo{ };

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

			Replay                     m_replay;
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
			explicit hold_rig_t( replay_demo_t demo = walking_run( ), bool holds = false ) {
				replay_sources_t sources{ };

				if( holds )
					sources.m_move = move;

				sources.m_set_source = set_source;
				sources.m_teleport   = teleport;
				sources.m_place      = place;
				sources.m_run        = run;
				sources.m_entity     = entity;
				sources.m_field      = read_field;
				sources.m_sweep      = sweep;
				sources.m_set_damage = set_damage;
				sources.m_context    = this;
				m_replay.set_sources( sources, "test" );

				// the run's one signal, a ping at its 630.
				partner_signal_t ping{ };
				ping.m_tick    = 630;
				ping.m_command = "ping";
				demo.m_signals.push_back( ping );
				m_replay.use( demo, 0 );
			}

			static hold_rig_t& of( void* context ) {
				return *static_cast< hold_rig_t* >( context );
			}

			// is there an entity of the game's at index?
			bool entity_exists( std::int32_t index ) const {
				return index >= 0 && static_cast< std::size_t >( index ) < m_entities.size( ) &&
				       m_entities[ index ].m_class;
			}

			static bool move( void* context, std::int32_t index, const vector_t* position, const vector_t*,
			                  const vector_t* ) {
				of( context ).m_entities[ static_cast< std::size_t >( index ) ].m_position = *position;
				return true;
			}

			static bool set_source( void* context, std::int32_t, command_source_fn_t source, void* source_context ) {
				of( context ).m_source         = source;
				of( context ).m_source_context = source_context;

				return true;
			}

			static bool teleport( void* context, std::int32_t, const vector_t* position, const vector_t*,
			                      const vector_t* velocity ) {
				hold_rig_t& rig = of( context );
				rig.m_moved     = position != nullptr;

				if( position )
					rig.m_moved_to = *position;

				if( velocity )
					rig.m_velocity = *velocity;

				return true;
			}

			static bool place( void* context, std::int32_t, const vector_t& position, const vector_t& velocity ) {
				hold_rig_t& rig = of( context );
				rig.m_moved     = false;
				rig.m_moved_to  = position;
				rig.m_velocity  = velocity;
				++rig.m_placements;

				return true;
			}

			static bool run( void* context, const char* command ) {
				of( context ).m_signals.emplace_back( command );
				return true;
			}

			static bool entity( void* context, std::int32_t index, server_entity_t& out ) {
				const hold_rig_t& rig = of( context );

				if( !rig.entity_exists( index ) )
					return false;

				out = rig.m_entities[ index ];
				return true;
			}

			static bool read_field( void* context, std::int32_t index, const char* field, std::int64_t& value ) {
				const hold_rig_t& rig = of( context );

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

				if( !rig.m_field || std::strcmp( field, rig.m_field ) != 0 || !rig.entity_exists( index ) )
					return false;

				value = rig.m_value;
				return true;
			}

			static bool sweep( void* context, const vector_t& from, const vector_t&, const vector_t&,
			                   const vector_t& maxs, const std::int32_t* only, std::size_t count, std::int32_t,
			                   sweep_t& out ) {
				const hold_rig_t& rig = of( context );

				if( !rig.m_trace )
					return false;

				out               = { };
				const auto sought = maxs.m_x > body_half ? rig.m_under : rig.m_in_way;

				// without a list of entities, nothing but a floor is in the world.
				if( only )
					out.m_hit = std::find( only, only + count, sought ) != only + count;
				else
					out.m_hit = rig.m_floor && from.m_z >= rig.m_floor_from && maxs.m_z <= 1.0f;

				out.m_entity = out.m_hit && only ? rig.m_in_way : 0;
				return true;
			}

			static bool set_damage( void* context, std::int32_t player, std::uint8_t mode ) {
				of( context ).m_value = mode;
				return player == 0;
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

					if( m_replay.fell( ) != body_reason_t::none )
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

		// our game's button 20, a cube at 33 by the run's, and our player's portal
		// gun with its pair of portals at 11 and 12.
		void add_used_things( hold_rig_t& rig ) {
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

		// the command played at a use of the run's: of the entity it used, through
		// its portal there; ours: our game has those things; swap: our colors swapped.
		player_command_t played_use( std::int16_t used, std::int16_t through, bool ours, bool swap ) {
			// the run: a use at its 650, its portal 124, and its cube 32 carried.
			replay_demo_t demo = walking_run( );
			demo.m_commands[ 50 ].m_command.m_buttons |= button_use;
			demo.m_commands[ 50 ].m_command.m_used         = used;
			demo.m_commands[ 50 ].m_command.m_used_through = through;

			gate_t portal{ };
			portal.m_kind   = gate_kind_t::portal;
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

			if( ours )
				add_used_things( rig );

			rig.m_replay.start( 1000 );
			return rig.command( 1050 );
		}

		// does the command press use on this entity, through this portal?
		bool uses_entity( const player_command_t& command, std::int32_t used, std::int32_t through ) {
			return ( command.m_buttons & button_use ) != 0 && command.m_used == used &&
			       command.m_used_through == through;
		}

		// what the run's client used goes to our server as ours: a map's
		// button by the run's index, a carried object as a pickup finds it,
		// through our portal for the run's; none when ours isn't there.
		bool test_uses_ours( ) {
			// a button, a carried cube found where it is, and both colors' portals;
			// none for a portal we don't know, things we haven't or no use at all.
			const bool good = uses_entity( played_use( 20, 0, true, false ), 20, 0 ) &&
			                  uses_entity( played_use( 32, 0, true, false ), 33, 0 ) &&
			                  uses_entity( played_use( 20, 124, true, false ), 20, 11 ) &&
			                  uses_entity( played_use( 20, 124, true, true ), 20, 12 ) &&
			                  uses_entity( played_use( 20, 125, true, false ), 0, 0 ) &&
			                  uses_entity( played_use( 20, 0, false, false ), 0, 0 ) &&
			                  uses_entity( played_use( 32, 0, false, false ), 0, 0 ) &&
			                  uses_entity( played_use( 0, 0, true, false ), 0, 0 );
			if( !good )
				std::printf(
				    "    uses ours: %d %d, cube %d, through %d, swapped %d, unknown portal %d, none of ours %d\n",
				    played_use( 20, 0, true, false ).m_used, played_use( 20, 0, true, false ).m_buttons,
				    played_use( 32, 0, true, false ).m_used, played_use( 20, 124, true, false ).m_used_through,
				    played_use( 20, 124, true, true ).m_used_through, played_use( 20, 125, true, false ).m_used,
				    played_use( 20, 0, false, false ).m_used );

			return good;
		}

		// one tick followed, the partner found at x.
		follow_t follow_at( Replay& replay, std::int32_t tick, float x ) {
			player_state_t player{ };
			player.m_known    = true;
			player.m_position = { x, 0.0f, 0.0f };

			return replay.follow( tick, player );
		}

		// placed on its run, a step through a portal is a teleport to its far side,
		// once; every other step is a placement.
		bool test_through_portal( ) {
			// a run that jumps 950 units after its 650.
			replay_demo_t demo = walking_run( );

			for( demos::demo_moment_t& moment : demo.m_moments ) {
				if( moment.m_tick > 650 )
					moment.m_position.m_x += 950.0f;
			}

			hold_rig_t rig( demo );
			Replay&    replay  = rig.m_replay;
			const bool started = replay.start( 1000 );

			// up to the jump it is only placed.
			bool walked = true;

			for( std::int32_t tick = 1000; tick <= 1050; ++tick )
				walked = walked && follow_at( replay, tick, static_cast< float >( tick - 1000 ) ) == follow_t::none &&
				         !rig.m_moved;

			// at the jump it is teleported.
			const bool through = follow_at( replay, 1051, 50.0f ) == follow_t::none && rig.m_moved &&
			                     std::fabs( rig.m_moved_to.m_x - 1001.0f ) < 0.001f && replay.jumps( ) == 1;

			// and placed again after it.
			const bool on = follow_at( replay, 1052, 1001.0f ) == follow_t::none && !rig.m_moved &&
			                std::fabs( rig.m_moved_to.m_x - 1002.0f ) < 0.001f && replay.jumps( ) == 1;
			if( !( started && walked && through && on ) )
				std::printf( "    through a portal: started %d walked %d through %d (%.1f) on %d\n", started, walked,
				             through, static_cast< double >( rig.m_moved_to.m_x ), on );

			return started && walked && through && on;
		}

		// the run's press of a button, as an outcome.
		partner_outcome_t button_press( ) {
			partner_outcome_t press{ };
			press.m_tick     = 682;
			press.m_kind     = outcome_kind_t::press;
			press.m_entity   = 110;
			press.m_position = { 4040.0f, -470.5f, 160.0f };
			copy_text( press.m_name, sizeof( press.m_name ), "button_fling_1" );

			return press;
		}

		// the run's pickup of the unnamed entity 49.
		partner_outcome_t ball_pickup( ) {
			partner_outcome_t pickup = button_press( );
			pickup.m_kind            = outcome_kind_t::pickup;
			pickup.m_entity          = 49;
			pickup.m_name[ 0 ]       = '\0';

			return pickup;
		}

		bool has( const std::string& text, const char* part ) {
			return text.find( part ) != std::string::npos;
		}

		// does doing an outcome of this kind for the orange player run part?
		bool delivers( outcome_kind_t kind, const char* part, std::string& line ) {
			const bool carried = kind == outcome_kind_t::pickup || kind == outcome_kind_t::drop;

			partner_outcome_t one = carried ? ball_pickup( ) : button_press( );
			one.m_kind            = kind;

			return deliver_command( one, 1, "prop_weighted_cube", { 1.0f, 2.0f, 3.0f }, line ) && has( line, part ) &&
			       has( line, player_script( 1 ) );
		}

		// the relay's parameter read back, and only from our own relay.
		bool relay_is_heard( ) {
			std::int32_t slot{ -1 }, entity{ -1 };
			bool         down{ };

			return relay_heard( "p2sr_outcome", "FireUser4", "p2sr 1 110 1", slot, entity, down ) && slot == 1 &&
			       entity == 110 && down &&
			       relay_heard( "P2SR_OUTCOME", "fireuser4", "p2sr 0 49 0", slot, entity, down ) && slot == 0 &&
			       entity == 49 && !down && !relay_heard( "other", "FireUser4", "p2sr 1 110 1", slot, entity, down ) &&
			       !relay_heard( "p2sr_outcome", "FireUser1", "p2sr 1 110 1", slot, entity, down ) &&
			       !relay_heard( "p2sr_outcome", "FireUser4", "p2sr 2 110 1", slot, entity, down ) &&
			       !relay_heard( "p2sr_outcome", "FireUser4", "p2sr 1 110 1 2", slot, entity, down ) &&
			       !relay_heard( "p2sr_outcome", "FireUser4", "p2sr 1 110", slot, entity, down ) &&
			       !relay_heard( "p2sr_outcome", "FireUser4", nullptr, slot, entity, down );
		}

		// the console lines that set up an outcome's relay and do it for the
		// player, and the relay's parameter read back.
		bool test_outcome_commands( ) {
			const partner_outcome_t press  = button_press( );
			const partner_outcome_t pickup = ball_pickup( );
			partner_outcome_t       portal = press;
			portal.m_kind                  = outcome_kind_t::portal;
			portal.m_entity                = -1;
			const vector_t at{ 1.0f, 2.0f, 3.0f };

			// a named button and an unnamed cube get a relay; a portal, a third
			// player and an entity without name or class don't.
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

			// a name that would end the script's string is refused.
			partner_outcome_t bad = press;
			copy_text( bad.m_name, sizeof( bad.m_name ), "a\"b" );
			const bool refused = !relay_command( bad, 1, nullptr, at, quoted ) &&
			                     !deliver_command( bad, 1, nullptr, at, quoted );

			// an unnamed button: the one of its class where the run's stood.
			partner_outcome_t unnamed = press;
			unnamed.m_name[ 0 ]       = '\0';
			std::string by_class;
			const bool  placed =
			    relay_command( unnamed, 1, "prop_button", unnamed.m_position, by_class ) && by_class.size( ) < 512 &&
			    has( by_class, R"(FindByClassnameNearest("prop_button",Vector(4040.00,-470.50,160.00),32))" ) &&
			    !relay_command( unnamed, 1, nullptr, at, none );

			// each kind of outcome has its own input; a portal has none.
			const bool delivered = delivers( outcome_kind_t::press, R"("PressIn","",0,)", line ) &&
			                       delivers( outcome_kind_t::release, R"("PressOut","",0,)", line ) &&
			                       delivers( outcome_kind_t::use, R"("Use","",0,)", line ) &&
			                       delivers( outcome_kind_t::pickup, R"("Use","",0,)", line ) &&
			                       delivers( outcome_kind_t::drop, R"("ForceDropPhysObjects")", line ) &&
			                       !deliver_command( portal, 1, nullptr, at, line );

			const bool heard = relay_is_heard( );
			if( !( relays && refused && placed && delivered && heard ) )
				std::printf(
				    "    outcome commands: relays %d (%s) refused %d placed %d (%s) delivered %d (%s) heard %d\n",
				    relays, relay.c_str( ), refused, placed, by_class.c_str( ), delivered, line.c_str( ), heard );

			return relays && refused && placed && delivered && heard;
		}

		// each press's release follows it: none of a button the other robot pressed.
		// every outcome is after the run's start and in tick order.
		bool outcomes_in_order( const replay_demo_t& demo ) {
			bool                        ordered = !demo.m_outcomes.empty( );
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

			return ordered;
		}

		// the ten coop world records with board demos (P2SR_TEST_DEMOS): each
		// partner's outcomes read, in order.
		bool test_world_record_outcomes( ) {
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
				replay_demo_t demo;
				const bool    read = replay_of( folder, pair.m_partner, pair.m_other, 1, demo );

				if( read && outcomes_in_order( demo ) )
					continue;

				std::printf( "    world record outcomes: %s read %d, %zu outcomes\n", pair.m_map, read,
				             demo.m_outcomes.size( ) );
				all = false;
			}

			return all;
		}

		// a portal open from the run's tick open, at x.
		gate_t open_portal( std::int32_t owner, std::int32_t number, float x, std::int32_t open ) {
			gate_t gate     = named( "portal", gate_kind_t::portal );
			gate.m_owner    = owner;
			gate.m_portal   = number;
			gate.m_position = { x, 0.0f, 0.0f };
			gate.m_open     = open;

			return gate;
		}

		// is a use at the run's tick from the eye to x this far?
		bool use_is_far( const std::vector< gate_t >& gates, std::int32_t tick, float x, float wanted ) {
			const float distance = use_distance( gates, tick, { 30.0f, 0.0f, 0.0f }, { x, 0.0f, 0.0f } );

			return std::fabs( distance - wanted ) < 0.01f;
		}

		bool uses_entity_of( const replay_demo_t& demo, std::int32_t entity ) {
			for( const partner_outcome_t& outcome : demo.m_outcomes ) {
				if( outcome.m_kind == outcome_kind_t::use && outcome.m_entity == entity )
					return true;
			}

			return false;
		}

		// a use reaches through a pair of portals open then; Buttons' lower
		// race_buttons are used through the floor portals beside them.
		bool test_use_through_portals( ) {
			const std::vector< gate_t > gates{ open_portal( 1, 1, 0.0f, 10 ), open_portal( 1, 2, 1000.0f, 10 ),
			                                   open_portal( 2, 1, 2000.0f, 10 ) };

			// through blue's pair; straight before it is placed, past blue's 1 and
			// orange's 1 (no pair), and when that is shorter.
			bool good = use_is_far( gates, 20, 1060.0f, 90.0f ) && use_is_far( gates, 5, 1060.0f, 1030.0f ) &&
			            use_is_far( gates, 20, 2050.0f, 1080.0f ) && use_is_far( gates, 20, 40.0f, 10.0f );
			if( !good )
				std::printf( "    use through portals: distances\n" );

			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;

			if( folder.empty( ) || !read_board_demo( folder, "111780", probe ) ) {
				std::printf( "    use through portals: Buttons skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return good;
			}

			// the WR's orange uses race_buttons 44 and 43 through its floor portal,
			// blue 50 and 59; neither the other's.
			replay_demo_t orange, blue;

			const bool read = replay_of( folder, "111780", "111781", 1, orange ) &&
			                  replay_of( folder, "111781", "111780", 0, blue );
			if( !read || !uses_entity_of( orange, 44 ) || !uses_entity_of( orange, 43 ) ||
			    uses_entity_of( orange, 50 ) || !uses_entity_of( blue, 50 ) || !uses_entity_of( blue, 59 ) ||
			    uses_entity_of( blue, 44 ) ) {
				std::printf( "    use through portals: Buttons read %d, orange 44 %d 43 %d, blue 50 %d 59 %d\n", read,
				             uses_entity_of( orange, 44 ), uses_entity_of( orange, 43 ), uses_entity_of( blue, 50 ),
				             uses_entity_of( blue, 59 ) );
				good = false;
			}

			return good;
		}

		bool take_source( void*, std::int32_t, command_source_fn_t, void* ) {
			return true;
		}

		bool take_teleport( void*, std::int32_t, const vector_t*, const vector_t*, const vector_t* ) {
			return true;
		}

		bool take_place( void*, std::int32_t, const vector_t&, const vector_t& ) {
			return true;
		}

		// a game that takes the partner's commands and moves and tells nothing back.
		replay_sources_t idle_sources( void* context ) {
			replay_sources_t sources{ };
			sources.m_set_source = take_source;
			sources.m_teleport   = take_teleport;
			sources.m_place      = take_place;
			sources.m_context    = context;

			return sources;
		}

		// a replay's world for its outcomes: the console lines it runs.
		struct outcome_world_t {
			std::vector< std::string > m_lines;
		};

		bool keep_line( void* context, const char* line ) {
			static_cast< outcome_world_t* >( context )->m_lines.emplace_back( line );
			return true;
		}

		replay_sources_t outcome_sources( outcome_world_t& world ) {
			replay_sources_t sources = idle_sources( &world );
			sources.m_run            = keep_line;

			return sources;
		}

		// is the nth of these presses of this kind on this tick?
		bool press_is( const std::vector< const partner_outcome_t* >& presses, std::size_t index, outcome_kind_t kind,
		               std::int32_t tick ) {
			return index < presses.size( ) && presses[ index ]->m_kind == kind && presses[ index ]->m_tick == tick;
		}

		// the demo's outcomes name both of orange's presses of button_fling_1, and
		// none of blue's button_fling_2; the door opens at 687.
		bool fling_presses_listed( bool read, const replay_demo_t& demo,
		                           std::vector< const partner_outcome_t* >& presses ) {
			const gate_t* door = find_gate( demo.m_gates, "transition_exit_doorway_1" );
			bool          blue{ };

			for( const partner_outcome_t& outcome : demo.m_outcomes ) {
				if( std::strcmp( outcome.m_name, "button_fling_1" ) == 0 && outcome.m_tick < 700 )
					presses.push_back( &outcome );

				blue = blue || std::strcmp( outcome.m_name, "button_fling_2" ) == 0;
			}

			const bool listed = read && door && door->m_open == 687 && presses.size( ) == 4 &&
			                    press_is( presses, 0, outcome_kind_t::press, 681 ) &&
			                    press_is( presses, 1, outcome_kind_t::release, 683 ) &&
			                    press_is( presses, 2, outcome_kind_t::press, 687 ) &&
			                    press_is( presses, 3, outcome_kind_t::release, 691 ) && !blue;
			if( listed )
				return true;

			std::printf( "    fling crushers outcomes: read %d door %d, %zu of button_fling_1, blue's %d:\n", read,
			             door ? door->m_open : -1, presses.size( ), blue );

			for( const partner_outcome_t& outcome : demo.m_outcomes )
				std::printf( "      %d %s %s %d\n", outcome.m_tick, outcome_kind_name( outcome.m_kind ), outcome.m_name,
				             outcome.m_entity );

			return false;
		}

		// what was done to button_fling_1 by these lines, in order: "in" and "out";
		// armed: its relay was set up.
		std::vector< std::string > fling_presses_done( const std::vector< std::string >& lines, bool& armed ) {
			std::vector< std::string > done;

			for( const std::string& line : lines ) {
				if( line.find( "button_fling_1" ) == std::string::npos )
					continue;

				if( line.find( "AddOutput" ) != std::string::npos )
					armed = true;

				else if( line.find( "PressIn" ) != std::string::npos )
					done.emplace_back( "in" );

				else if( line.find( "PressOut" ) != std::string::npos )
					done.emplace_back( "out" );
			}

			return done;
		}

		// Fling Crushers (P2SR_TEST_DEMOS): the start door opens on two presses of
		// button_fling_1 within 2 s. played back, the smoothed path touches the
		// button once, so the second press is done for the partner.
		bool test_fling_crushers_outcomes( ) {
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;

			if( folder.empty( ) || !read_board_demo( folder, "124194", probe ) ) {
				std::printf( "    fling crushers outcomes: skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return true;
			}

			// hero (orange, 124194) and Rex (blue, host, 124195); the partner plays orange.
			replay_demo_t                           demo;
			const bool                              read = replay_of( folder, "124194", "124195", 1, demo );
			std::vector< const partner_outcome_t* > presses;

			if( !fling_presses_listed( read, demo, presses ) )
				return false;

			// played: our game makes the first press and nothing more.
			outcome_world_t        world;
			Replay                 replay;
			constexpr std::int32_t start     = 1000;
			const std::int32_t     run_start = demo.m_run_start;
			replay.set_sources( outcome_sources( world ), "test" );
			replay.use( demo, 1 );
			replay.start( start );
			char first[ 48 ];
			std::snprintf( first, sizeof( first ), "p2sr 1 %d 1", presses[ 0 ]->m_entity );

			for( std::int32_t tick = start; tick <= start + 700 - run_start; ++tick ) {
				if( tick == start + 681 - run_start )
					replay.heard( "p2sr_outcome", "FireUser4", first, tick );

				// the partner is found on the run's path.
				player_state_t partner{ };
				partner.m_known = true;
				path_t at{ };
				path_at( replay.demo( ).m_moments, replay.player_tick( tick ), at );
				partner.m_position = at.m_position;
				replay.follow( tick, partner );
			}

			// the button is let go of, pressed again and let go of, on the run's ticks.
			bool                             armed{ };
			const std::vector< std::string > done = fling_presses_done( world.m_lines, armed );

			const bool played = armed && presses[ 0 ]->m_landed == start + 681 - run_start && done.size( ) == 3 &&
			                    done[ 0 ] == "out" && done[ 1 ] == "in" && done[ 2 ] == "out" &&
			                    presses[ 1 ]->m_delivered == start + 684 - run_start &&
			                    presses[ 2 ]->m_delivered == start + 688 - run_start &&
			                    presses[ 3 ]->m_delivered == start + 692 - run_start && replay.outcomes_landed( ) == 1;
			if( !played )
				std::printf( "    fling crushers outcomes: armed %d, first landed %d, %zu done, delivered %d %d (%u "
				             "landed %u delivered %u missed)\n",
				             armed, presses[ 0 ]->m_landed, done.size( ), presses[ 1 ]->m_delivered,
				             presses[ 2 ]->m_delivered, replay.outcomes_landed( ), replay.outcomes_delivered( ),
				             replay.outcomes_missed( ) );

			return played;
		}

		// the run's orange portal of this number, shot on tick.
		partner_outcome_t orange_portal( std::int32_t number, std::int32_t tick, const vector_t& at,
		                                 const vector_t& angles ) {
			partner_outcome_t portal{ };
			portal.m_tick     = tick;
			portal.m_kind     = outcome_kind_t::portal;
			portal.m_entity   = -1;
			portal.m_portal   = number;
			portal.m_position = at;
			portal.m_angles   = angles;
			copy_text( portal.m_name, sizeof( portal.m_name ), number == 1 ? "orange portal 1" : "orange portal 2" );

			return portal;
		}

		partner_outcome_t first_shot( ) {
			return orange_portal( 1, 620, { 100.0f, 0.0f, 0.0f }, { 0.0f, 90.0f, 0.0f } );
		}

		partner_outcome_t second_shot( ) {
			return orange_portal( 2, 640, { 200.0f, 0.0f, 64.0f }, { -90.0f, 0.0f, 0.0f } );
		}

		// whether a shot of ours counts, and what is done when none did.
		bool portal_decided( ) {
			const partner_outcome_t first  = first_shot( );
			const partner_outcome_t second = second_shot( );
			const own_portal_t      none{ };
			const own_portal_t      known{ { 260.0f, 0.0f, 64.0f }, true };
			partner_outcome_t       landed = first;
			landed.m_landed                = 1020;

			return portal_lands( first, 0, { 120.0f, 0.0f, 0.0f }, 620 ) &&
			       portal_lands( first, 0, { 100.0f, 0.0f, 0.0f }, 620 - outcome_early ) &&
			       !portal_lands( first, 1, { 100.0f, 0.0f, 0.0f }, 620 ) &&
			       !portal_lands( first, 0, { 100.0f, 51.0f, 0.0f }, 620 ) &&
			       !portal_lands( first, 0, { 100.0f, 0.0f, 0.0f }, 620 + outcome_late + 1 ) &&
			       portal_fallback( landed, known, 947 ) == portal_fallback_t::landed &&
			       portal_fallback( second, known, -1 ) == portal_fallback_t::place &&
			       portal_fallback( second, none, -1 ) == portal_fallback_t::no_portal &&
			       portal_fallback( second, known, 947 ) == portal_fallback_t::linked &&
			       portal_fallback( second, none, 947 ) == portal_fallback_t::linked;
		}

		// a portal we placed before is found where it was, and moved as player 1,
		// whichever robot has the controls.
		bool portal_commanded( std::string& line ) {
			const partner_outcome_t second = second_shot( );
			const own_portal_t      known{ { 260.0f, 0.0f, 64.0f }, true };
			std::string             refused;
			partner_outcome_t       press = first_shot( );
			press.m_kind                  = outcome_kind_t::press;

			return place_portal_command( second, portal_fallback_t::place, known, -1, line ) &&
			       line.rfind( "cmd1 script ", 0 ) == 0 &&
			       line.find( R"(FindByClassnameNearest("prop_portal",Vector(260.00,0.00,64.00),8))" ) !=
			           std::string::npos &&
			       line.find( R"("NewLocation","200.000 0.000 64.000 -90.000 0.000 0.000",0,null,null)" ) !=
			           std::string::npos &&
			       line.find( "p2sr_f" ) == std::string::npos &&
			       !place_portal_command( press, portal_fallback_t::place, known, -1, refused ) &&
			       !place_portal_command( second, portal_fallback_t::no_portal, known, -1, refused ) &&
			       !place_portal_command( second, portal_fallback_t::linked, known, -1, refused );
		}

		// a game where orange (player 2) holds the gun 60 of linkage 2, whose pair
		// is 124 and 947; blue's gun and pair are linkage 1.
		struct linked_world_t {
			outcome_world_t m_outcomes;
			bool            m_gun{ true };
			bool            m_placed{ };
		};

		bool linked_entity( void* context, std::int32_t index, server_entity_t& entity ) {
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
		}

		bool keep_linked_line( void* context, const char* line ) {
			static_cast< linked_world_t* >( context )->m_outcomes.m_lines.emplace_back( line );
			return true;
		}

		// a portal never placed yet, or one of the map's own, is found by its
		// portal gun's linkage group.
		bool portal_linked( std::string& line ) {
			linked_world_t world;

			return linked_portal( linked_entity, &world, 1, 1 ) == 124 &&
			       linked_portal( linked_entity, &world, 1, 2 ) == 947 &&
			       linked_portal( linked_entity, &world, 0, 2 ) == -1 && linked_portal( nullptr, &world, 1, 2 ) == -1 &&
			       place_portal_command( second_shot( ), portal_fallback_t::linked, { }, 947, line ) &&
			       line.rfind( "cmd1 script ", 0 ) == 0 &&
			       line.find( R"({::p2sr_o<-p2sr_f(Entities.FindByClassname(null,"prop_portal"),947)})" ) !=
			           std::string::npos &&
			       line.find( R"("NewLocation","200.000 0.000 64.000 -90.000 0.000 0.000",0,null,null)" ) !=
			           std::string::npos &&
			       line.find( "FindByClassnameNearest" ) == std::string::npos && line.size( ) < 512;
		}

		// our shot's portal far from the run's in its turn is misplaced.
		bool portal_misplaced( ) {
			const partner_outcome_t second = second_shot( );

			return misplaced( second, 1, { 260.0f, 0.0f, 64.0f }, 640 - outcome_early ) &&
			       misplaced( second, 1, { 260.0f, 0.0f, 64.0f }, 640 + outcome_late ) &&
			       !misplaced( second, 1, { 200.0f, 40.0f, 64.0f }, 640 ) &&
			       !misplaced( second, 0, { 260.0f, 0.0f, 64.0f }, 640 ) &&
			       !misplaced( second, 1, { 260.0f, 0.0f, 64.0f }, 640 + outcome_late + 1 ) &&
			       !misplaced( first_shot( ), 1, { 260.0f, 0.0f, 64.0f }, 620 );
		}

		// the ticks from to to, the partner found on the walking run.
		void follow_walking( Replay& replay, std::int32_t from, std::int32_t to ) {
			for( std::int32_t tick = from; tick <= to; ++tick ) {
				player_state_t partner{ };
				partner.m_known    = true;
				partner.m_position = { static_cast< float >( replay.player_tick( tick ) - 600 ), 0.0f, 0.0f };
				replay.follow( tick, partner );
			}
		}

		// the first lands by its own shot, the second lands 60 units off and is
		// placed for it at once.
		bool portal_off_placed( ) {
			constexpr std::int32_t start = 1000;
			replay_demo_t          demo  = walking_run( );
			demo.m_outcomes              = { first_shot( ), second_shot( ) };
			outcome_world_t world;
			Replay          replay;
			replay.set_sources( outcome_sources( world ), "test" );
			replay.use( demo, 1 );
			replay.start( start );

			follow_walking( replay, start, start + 20 );
			replay.portal( { 1, 0, { 101.0f, 0.0f, 0.0f }, start + 20 } );
			follow_walking( replay, start + 21, start + 41 );
			replay.portal( { 1, 1, { 260.0f, 0.0f, 64.0f }, start + 41 } );

			// the other player's portal is never taken for its own.
			replay.portal( { 0, 1, { 300.0f, 0.0f, 64.0f }, start + 42 } );
			follow_walking( replay, start + 42, start + 60 );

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
			if( !played )
				std::printf( "    portal fallback: landed %d delivered %d, %zu moves\n", one.m_landed, two.m_delivered,
				             moves );

			return played;
		}

		// none of that pair in our game: missed, nothing run.
		bool portal_without_pair( ) {
			constexpr std::int32_t start = 1000;
			replay_demo_t          lone  = walking_run( );
			lone.m_outcomes              = { second_shot( ) };
			outcome_world_t empty;
			Replay          alone;
			alone.set_sources( outcome_sources( empty ), "test" );
			alone.use( lone, 1 );
			alone.start( start );
			follow_walking( alone, start, start + 60 );

			return alone.outcomes_missed( ) == 1 && alone.outcomes_delivered( ) == 0 && empty.m_lines.empty( );
		}

		// never placed in our game: its prop_portal is moved, by its gun's linkage
		// group. the run's death then takes down the one of ours still up, once,
		// and the other robot's stays.
		bool portal_linked_played( ) {
			constexpr std::int32_t start = 1000;
			linked_world_t         world;

			replay_sources_t sources = outcome_sources( world.m_outcomes );
			sources.m_entity         = linked_entity;
			sources.m_context        = &world;
			sources.m_run            = keep_linked_line;

			replay_demo_t second_only = walking_run( );
			second_only.m_outcomes    = { second_shot( ) };
			Replay pair;
			pair.set_sources( sources, "test" );
			pair.use( second_only, 1 );
			pair.start( start );
			follow_walking( pair, start, start + 60 );

			const std::vector< std::string >& lines = world.m_outcomes.m_lines;
			const bool found_linked                 = pair.outcomes_delivered( ) == 1 && pair.outcomes_missed( ) == 0 &&
			                          lines.size( ) == 1 &&
			                          lines[ 0 ].find( "prop_portal\"),947)" ) != std::string::npos;

			// the death at the run's 610.
			replay_demo_t dying = walking_run( );
			dying.m_outcomes    = { second_shot( ) };
			dying.m_deaths      = { 610 };
			world.m_outcomes.m_lines.clear( );
			world.m_placed = true;
			pair.use( dying, 1 );
			pair.start( start );
			follow_walking( pair, start, start + 9 );
			const bool kept = lines.empty( );
			follow_walking( pair, start + 10, start + 20 );
			const bool closed = kept && lines.size( ) == 1 && lines[ 0 ] == close_portal_command( 124 ) &&
			                    lines[ 0 ].find( "\"Fizzle\"" ) != std::string::npos;
			if( !( found_linked && closed ) )
				std::printf( "    portal fallback: linked played %d closed %d\n", found_linked, closed );

			return found_linked && closed;
		}

		// a portal of the run's that the player's own shot didn't land near is
		// placed for it: its own of that pair, moved with NewLocation, and counted
		// as done. without a portal of that pair it is missed.
		bool test_portal_fallback( ) {
			const bool  decided = portal_decided( );
			std::string line;
			const bool  commanded = portal_commanded( line );

			// found by its portal gun, but not without the gun.
			std::string    linked_line;
			const bool     linked = portal_linked( linked_line );
			linked_world_t gunless;
			gunless.m_gun          = false;
			const bool linked_none = linked_portal( linked_entity, &gunless, 1, 2 ) == -1;

			// judged, then played.
			const bool off          = portal_misplaced( );
			const bool played       = portal_off_placed( );
			const bool missed       = portal_without_pair( );
			const bool found_linked = portal_linked_played( );

			const bool good = decided && commanded && linked && linked_none && off && played && missed && found_linked;
			if( !good )
				std::printf( "    portal fallback: decided %d commanded %d (%s) linked %d (%s) none %d off %d played "
				             "%d missed %d linked played %d\n",
				             decided, commanded, line.c_str( ), linked, linked_line.c_str( ), linked_none, off, played,
				             missed, found_linked );

			return good;
		}

		// is this the run's way with its ball: carried from about 1505, its last
		// packet in hand 1528, gone 1531, the door open 1535?
		bool ball_run_is( bool read, const gate_t* door, const replay_demo_t& demo,
		                  std::vector< partner_held_t >::const_iterator ball ) {
			const bool run = read && door && door->m_open == 1535 && ball != demo.m_held.end( ) && ball->m_to == 1531 &&
			                 !ball->m_path.empty( ) && ball->m_path.back( ).m_tick == 1528 &&
			                 door->m_open - ball->m_to <= 4;
			if( !run )
				std::printf( "    bridge testing ball: run %d (%d, %d)\n", run, door ? door->m_open : -1,
				             ball != demo.m_held.end( ) ? ball->m_to : -1 );

			return run;
		}

		// the game: our ball, entity 32, and our partner.
		struct ball_world_t {
			vector_t     m_ball{ };
			vector_t     m_partner{ };
			std::int32_t m_teleports{ };  // moved by a pull-back
			std::int32_t m_moves{ };      // the ball moved
		};

		bool ball_teleport( void* context, std::int32_t, const vector_t* position, const vector_t*, const vector_t* ) {
			auto& game = *static_cast< ball_world_t* >( context );

			if( position ) {
				game.m_partner = *position;
				++game.m_teleports;
			}

			return true;
		}

		bool ball_entity( void* context, std::int32_t index, server_entity_t& entity ) {
			if( index != 32 )
				return false;

			entity            = { };
			entity.m_class    = "prop_weighted_cube";
			entity.m_position = static_cast< ball_world_t* >( context )->m_ball;

			return true;
		}

		bool ball_move( void* context, std::int32_t index, const vector_t* position, const vector_t*,
		                const vector_t* ) {
			auto& game = *static_cast< ball_world_t* >( context );

			if( index != 32 || !position )
				return false;

			game.m_ball = *position;
			++game.m_moves;

			return true;
		}

		float distance_between( const vector_t& one, const vector_t& other ) {
			return std::hypot( one.m_x - other.m_x, one.m_y - other.m_y, one.m_z - other.m_z );
		}

		// the ball at the last place the run's was by then: rolling to the partner,
		// then in its hands.
		void ball_as_run( ball_world_t& world, const partner_held_t& held, std::int32_t tick ) {
			for( const std::vector< demos::demo_moment_t >* points : { &held.m_coming, &held.m_path } ) {
				for( const demos::demo_moment_t& point : *points ) {
					if( point.m_tick <= tick )
						world.m_ball = point.m_position;
				}
			}
		}

		// Bridge Testing (P2SR_TEST_DEMOS): the first door opens once the ball is at
		// the laser's socket. when our portal misses, the partner is pulled back
		// across the wall and the ball it held is put back in its hands.
		bool test_bridge_testing_ball( ) {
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
			const auto    ball =
			    std::find_if( demo.m_held.cbegin( ), demo.m_held.cend( ),
			                  []( const partner_held_t& one ) { return one.m_from >= 1500 && one.m_from <= 1510; } );

			if( !ball_run_is( read, door, demo, ball ) )
				return false;

			// our partner plays it, in a game of just the ball.
			ball_world_t     world;
			const vector_t   socket{ -1936.0f, -1481.0f, -224.0f };
			replay_sources_t sources = idle_sources( &world );
			sources.m_teleport       = ball_teleport;
			sources.m_entity         = ball_entity;
			sources.m_move           = ball_move;

			const partner_held_t held = *ball;
			demo.m_falls.clear( );  // only what the hold moves is counted
			Replay replay;
			replay.set_sources( sources, "test" );
			replay.use( demo, 1 );
			const std::vector< demos::demo_moment_t >& moments   = replay.demo( ).m_moments;
			const std::int32_t                         run_start = replay.demo( ).m_run_start;
			const std::int32_t                         start     = 1000;
			replay.start( start );

			// it follows its run up to its portal, the ball where the run's was; at
			// the run's jump it stays at the wall until pulled back, then walks on.
			float        before{ -1.0f };
			bool         door_open{ };
			std::int32_t went_on{ -1 };

			for( std::int32_t tick = start + 1500 - run_start; tick <= start + 1700 - run_start; ++tick ) {
				path_t at{ };
				path_at( moments, replay.player_tick( tick ), at );

				if( world.m_teleports > 0 )
					world.m_partner = at.m_position;

				else if( replay.player_tick( tick ) <= 1528 ) {
					world.m_partner = at.m_position;
					ball_as_run( world, held, replay.player_tick( tick ) );
					before = distance_between( world.m_ball, socket );
				}

				player_state_t partner{ };
				partner.m_known    = true;
				partner.m_position = world.m_partner;
				replay.follow( tick, partner );

				// the run's ball was in the socket by 1531: ours must be put there too.
				if( distance_between( world.m_ball, socket ) < 48.0f && replay.player_tick( tick ) <= 1531 )
					door_open = true;

				if( went_on < 0 && replay.player_tick( tick ) > 1565 )
					went_on = tick;
			}

			// left to the game's hold while it held it, and put back once,
			// at once after the teleport left it behind.
			const bool carried = before > 500.0f && world.m_teleports == 1 && world.m_moves == 1 && door_open &&
			                     went_on > 0 && went_on - ( start + 1565 - run_start ) < 120;
			if( !carried )
				std::printf( "    bridge testing ball: %.0f before, %d teleports, %d moves, the ball %.0f from the "
				             "socket, door %d, went on %d\n",
				             static_cast< double >( before ), world.m_teleports, world.m_moves,
				             static_cast< double >( distance_between( world.m_ball, socket ) ), door_open, went_on );

			return carried;
		}

		// how many of its press at 640 and release at 650 the outcomes have, the
		// ball let go of at let_go.
		std::ptrdiff_t held_presses( std::int32_t let_go ) {
			// the run: the button down from 640 to 650.
			replay_demo_t         demo = walking_run( );
			demos::press_change_t change{ };
			change.m_tick     = 640;
			change.m_entity   = 219;
			change.m_kind     = demos::press_kind_t::touch;
			change.m_down     = true;
			change.m_position = { 160.0f, 0.0f, 0.0f };
			demo.m_presses.push_back( change );
			change.m_tick = 650;
			change.m_down = false;
			demo.m_presses.push_back( change );

			// and the ball in the player's hands, moving a unit a tick.
			partner_held_t held{ };
			held.m_entity = 50;
			held.m_from   = 620;
			held.m_to     = let_go;
			held.m_path.push_back( { 620, { 90.0f, 0.0f, 40.0f }, { }, { }, 0, 0, 620 } );
			held.m_path.push_back(
			    { let_go, { 90.0f + static_cast< float >( let_go - 620 ), 0.0f, 40.0f }, { }, { }, 0, 0, let_go } );
			demo.m_held.push_back( held );

			std::vector< partner_outcome_t > outcomes;
			outcomes_from( demo, nullptr, outcomes );
			std::ptrdiff_t count{ };

			for( const partner_outcome_t& outcome : outcomes ) {
				const bool down = outcome.m_kind == outcome_kind_t::press && outcome.m_tick == 640;
				const bool up   = outcome.m_kind == outcome_kind_t::release && outcome.m_tick == 650;
				count += down || up ? 1 : 0;
			}

			return count;
		}

		// a floor button too far from the player goes down under the ball in its
		// hands (Separation's), and comes up again; out of its hands it isn't its press.
		bool test_held_object_presses( ) {
			return held_presses( 660 ) == 2 && held_presses( 630 ) == 0;
		}

		// a game with the run's cube 32, in the player's hands or not.
		struct pickup_world_t {
			outcome_world_t m_outcomes;
			vector_t        m_cube;
			bool            m_held;
			std::int32_t    m_moves{ };
		};

		bool pickup_entity( void* context, std::int32_t index, server_entity_t& entity ) {
			if( index != 32 )
				return false;

			entity            = { };
			entity.m_class    = "prop_weighted_cube";
			entity.m_position = static_cast< pickup_world_t* >( context )->m_cube;

			return true;
		}

		bool pickup_field( void* context, std::int32_t index, const char* name, std::int64_t& value ) {
			value = static_cast< pickup_world_t* >( context )->m_held ? 32 : -1;
			return index == 2 && std::strcmp( name, "m_hAttachedObject" ) == 0;
		}

		bool pickup_move( void* context, std::int32_t index, const vector_t* position, const vector_t*,
		                  const vector_t* ) {
			auto& game = *static_cast< pickup_world_t* >( context );

			if( index != 32 || !position )
				return false;

			game.m_cube = *position;
			++game.m_moves;

			return true;
		}

		bool pickup_line( void* context, const char* line ) {
			static_cast< pickup_world_t* >( context )->m_outcomes.m_lines.emplace_back( line );
			return true;
		}

		// the run's pickup at 630 played, our cube this far above where the run
		// took it, or held already.
		bool pickup_comes( float above, bool held ) {
			partner_outcome_t pickup{ };
			pickup.m_tick      = 630;
			pickup.m_kind      = outcome_kind_t::pickup;
			pickup.m_entity    = 32;
			pickup.m_position  = { 30.0f, 0.0f, 64.0f };
			pickup.m_landed    = -1;
			pickup.m_delivered = -1;

			pickup_world_t   world{ { }, { 30.0f, 0.0f, 64.0f + above }, held };
			replay_sources_t sources = outcome_sources( world.m_outcomes );
			sources.m_entity         = pickup_entity;
			sources.m_field          = pickup_field;
			sources.m_move           = pickup_move;
			sources.m_run            = pickup_line;
			sources.m_context        = &world;

			replay_demo_t demo = walking_run( );
			demo.m_outcomes    = { pickup };
			Replay replay;
			replay.set_sources( sources, "test" );
			replay.use( demo, 1 );
			constexpr std::int32_t start = 1000;
			replay.start( start );
			follow_walking( replay, start, start + 50 );

			// the pickup is done where the cube is taken: at its place, or put back.
			const char* at   = above > match_reach ? "Vector(30.00,0.00,64.00)" : "Vector(30.00,0.00,84.00)";
			bool        used = false;

			for( const std::string& line : world.m_outcomes.m_lines )
				used = used || ( has( line, R"("Use","",0,)" ) && has( line, at ) );

			const partner_outcome_t& done = replay.demo( ).m_outcomes[ 0 ];

			const bool good = ( world.m_moves >= 1 ) == ( above > match_reach ) && ( done.m_delivered >= 0 ) == !held &&
			                  ( done.m_landed >= 0 ) == held && !done.m_missed && used == !held;
			if( !good )
				std::printf( "    pickup comes later: %d moves, delivered %d, missed %d, used %d, %zu lines\n",
				             world.m_moves, done.m_delivered, done.m_missed, used, world.m_outcomes.m_lines.size( ) );

			return good;
		}

		// the run's cube comes some ticks later in our game than in the run: it is
		// put where the run took it and picked up for the partner. one near it but
		// not in its hands is too, and one in its hands is its own already.
		bool test_pickup_comes_later( ) {
			return pickup_comes( 226.0f, false ) && pickup_comes( 20.0f, false ) && pickup_comes( 20.0f, true );
		}

		void print_ticks( const char* what, const std::vector< std::int32_t >& ticks ) {
			std::printf( "    %s:", what );

			for( const std::int32_t tick : ticks )
				std::printf( " %d", tick );

			std::printf( "\n" );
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

		using ticks_t = std::vector< std::int32_t >;

		// a place on the path: its height and rise.
		struct path_place_t {
			float m_z;
			float m_rise;
		};

		// a guest's run around the first packet off the ground, at off.
		struct jump_case_t {
			std::int32_t                          m_off;
			std::initializer_list< path_place_t > m_places;   // from the tick five before off on
			std::initializer_list< std::int32_t > m_pressed;  // the ticks its jump key was down on
			bool                                  m_jumped;
			std::int32_t                          m_from;            // the commands the server had by the packet before
			std::int32_t                          m_to;              // and by the one after
			std::int32_t                          m_hole{ 700 };     // its client's clock skipped the ticks after it
			bool                                  m_twice{ false };  // its client's clock went back
		};

		// the ticks jump is down on once the presses are timed.
		ticks_t jump_ticks_of( const jump_case_t& one ) {
			replay_demo_t demo = walking_run( );
			std::int32_t  tick = 0;

			for( demos::demo_usercmd_t& command : demo.m_commands ) {
				const bool pressed = std::find( one.m_pressed.begin( ), one.m_pressed.end( ), command.m_tick ) !=
				                     one.m_pressed.end( );
				command.m_command.m_number  = command.m_tick;
				command.m_command.m_buttons = pressed ? button_jump : 0u;
			}

			for( const path_place_t& place : one.m_places ) {
				demos::demo_moment_t& moment =
				    demo.m_moments[ static_cast< std::size_t >( one.m_off - 5 + tick++ - 600 ) ];
				moment.m_position.m_z = place.m_z;
				moment.m_velocity.m_z = place.m_rise;
			}

			// the server's packets around off.
			const std::int32_t off = one.m_off;
			demo.m_packets         = { { 0, off - 3, one.m_from }, { 0, off + 2, one.m_to } };
			demo.m_runner_states = { { off - 3, -1.0f, false, true }, { off + 2, -1.0f, false, false, one.m_jumped } };
			demos::robot_track_t track{ };
			track.m_grounds = { { off - 20, -1 }, { off - 4, 0 }, { off, -1 } };

			const auto skipped = [ & ]( const demos::demo_usercmd_t& command ) {
				return command.m_tick > one.m_hole && command.m_tick <= off + 2;
			};

			demo.m_commands.erase( std::remove_if( demo.m_commands.begin( ), demo.m_commands.end( ), skipped ),
			                       demo.m_commands.end( ) );

			if( one.m_twice )
				double_ticks( demo.m_commands );

			time_presses( demo, track );
			ticks_t down;

			for( const demos::demo_usercmd_t& command : demo.m_commands ) {
				if( ( command.m_command.m_buttons & button_jump ) != 0 &&
				    demos::usercmd_at( demo.m_commands, command.m_tick ) == &command )
					down.push_back( command.m_tick );
			}

			return down;
		}

		// a guest's jumps on the ticks its robot took off on: Vertical Flings'
		// orange, on the floor in the run's packets up to 634 and 585, off it
		// from 635 and 586.
		bool test_jump_ticks( ) {
			// pressed at 632 while its path still lands: on 634, where it took off.
			const std::initializer_list< path_place_t > landing{ { -186.4f, -91.0f }, { -188.9f, -32.0f },
			                                                     { -191.5f, 27.0f },  { -192.0f, 86.0f },
			                                                     { -188.5f, 131.0f }, { -182.8f, 175.0f } };
			const ticks_t late = jump_ticks_of( { 635, landing, { 632, 633, 635 }, true, 631, 635 } );
			const ticks_t fell = jump_ticks_of( { 635, landing, { 632, 633, 635 }, false, 631, 635 } );

			// a press the server had before the first packet didn't make it.
			const ticks_t old = jump_ticks_of( { 635, landing, { 630 }, true, 631, 635 } );

			// its path rises before the robot did (586), or after it (Multifling's
			// 1146): the first tick off the floor. two units over it are still on
			// it (Laser Crusher's 818).
			const ticks_t early = jump_ticks_of( { 686,
			                                       { { -192.0f, 37.0f },
			                                         { -192.0f, 56.0f },
			                                         { -192.0f, 74.0f },
			                                         { -188.7f, 122.0f },
			                                         { -184.6f, 170.0f } },
			                                       { 684, 686 },
			                                       true,
			                                       680,
			                                       686 } );
			const ticks_t flat  = jump_ticks_of( { 646,
			                                       { { 64.0f, 0.0f },
			                                         { 64.0f, 0.0f },
			                                         { 64.0f, 0.0f },
			                                         { 64.0f, 0.0f },
			                                         { 64.0f, 0.0f },
			                                         { 64.0f, 0.0f },
			                                         { 66.2f, 66.0f } },
			                                       { 643, 644 },
			                                       true,
			                                       641,
			                                       647 } );
			const ticks_t near  = jump_ticks_of( { 618,
			                                       { { 0.0f, 13.0f },
			                                         { 0.0f, 25.0f },
			                                         { 0.0f, 38.0f },
			                                         { 0.7f, 83.0f },
			                                         { 1.7f, 128.0f },
			                                         { 3.8f, 173.0f } },
			                                       { 617, 618, 620 },
			                                       true,
			                                       616,
			                                       619 } );

			// no command of its own there (Separation's 449): one more is made.
			const ticks_t hole  = jump_ticks_of( { 635, landing, { 632, 633, 635 }, true, 631, 633, 633 } );
			const ticks_t twice = jump_ticks_of( { 635, landing, { 632, 633, 635 }, true, 631, 635, 700, true } );

			const bool same = hole == ticks_t{ 634 } && twice == ticks_t{ 634, 635 } && late == ticks_t{ 634, 635 } &&
			                  fell == ticks_t{ 632, 633, 635 } && old == ticks_t{ 630 } &&
			                  early == ticks_t{ 684, 686 } && flat == ticks_t{ 647 } && near == ticks_t{ 618, 620 };
			if( !same ) {
				for( const ticks_t& got : { late, fell, old, early, flat, near, hole, twice } )
					print_ticks( "jump ticks", got );
			}

			return same;
		}

		// a key down in every command from the first tick to the second.
		struct keys_t {
			std::int32_t m_from;
			std::int32_t m_to;
		};

		// orange's commands numbered as their ticks with these keys down, the
		// packets, and its portals 2 that the given demo saw come up.
		replay_demo_t press_run( std::initializer_list< keys_t > keys, std::vector< demos::server_tick_t > packets,
		                         std::initializer_list< std::int32_t > portals, std::uint32_t button = button_attack2,
		                         std::uint8_t seen = demos::seen_by_blue ) {
			replay_demo_t demo = walking_run( );
			demo.m_robot       = robot_t::orange;
			demo.m_packets     = std::move( packets );

			for( demos::demo_usercmd_t& command : demo.m_commands ) {
				bool down = false;

				for( const keys_t& key : keys )
					down = down || ( command.m_tick >= key.m_from && command.m_tick <= key.m_to );

				command.m_command.m_number  = command.m_tick;
				command.m_command.m_buttons = down ? button : 0u;
			}

			for( const std::int32_t open : portals ) {
				gate_t gate{ };
				gate.m_kind   = gate_kind_t::portal;
				gate.m_owner  = portal_owner( robot_t::orange );
				gate.m_portal = 2;
				gate.m_open   = open;
				gate.m_seen   = seen;
				demo.m_gates.push_back( gate );
			}

			return demo;
		}

		// the ticks with a key down once the presses are timed.
		ticks_t timed_ticks( replay_demo_t demo ) {
			time_presses( demo, { } );
			ticks_t down;

			for( const demos::demo_usercmd_t& command : demo.m_commands ) {
				if( command.m_command.m_buttons != 0 )
					down.push_back( command.m_tick );
			}

			return down;
		}

		// says what was got and clears good when it isn't what's wanted.
		void check_ticks( bool& good, const char* what, const ticks_t& got, const ticks_t& wanted ) {
			if( got == wanted )
				return;

			good = false;
			std::printf( "    press ticks: %s:", what );

			for( const std::int32_t tick : got )
				std::printf( " %d", tick );

			std::printf( "\n" );
		}

		// the timed ticks, and the command on tick named alone naming what is used.
		void check_use( bool& good, const char* what, replay_demo_t demo, const ticks_t& wanted,
		                std::int32_t named_tick ) {
			check_ticks( good, what, timed_ticks( demo ), wanted );
			time_presses( demo, { } );

			for( const demos::demo_usercmd_t& command : demo.m_commands )
				good = good && ( command.m_command.m_used == 20 ) == ( command.m_tick == named_tick );
		}

		// presses had by their packet go on the tick before it.
		void check_early_presses( bool& good ) {
			// had by 647 (Fling Crushers' orange 560 on 559), with its view; also
			// where its client's clock skipped the tick, or went back over it.
			replay_demo_t early = press_run( { { 650, 651 } }, { { 0, 645, 640 }, { 0, 649, 655 } }, { 648 } );
			check_ticks( good, "early", timed_ticks( early ), { 647 } );
			replay_demo_t viewed = early;
			time_presses( viewed, { } );
			good = good && demos::usercmd_at( viewed.m_commands, 647 )->m_command.m_angles.m_y == 50.0f;
			replay_demo_t skipped = early;
			skipped.m_commands.erase( skipped.m_commands.begin( ) + 46, skipped.m_commands.begin( ) + 50 );
			check_ticks( good, "skipped", timed_ticks( skipped ), { 647 } );
			replay_demo_t twice = early;
			double_ticks( twice.m_commands );
			check_ticks( good, "twice", timed_ticks( twice ), { 647 } );

			// a press on a command that no tick plays.
			for( demos::demo_usercmd_t& command : early.m_commands )
				command.m_command.m_number += 100;

			demos::demo_usercmd_t older = early.m_commands[ 50 ];
			older.m_command.m_number    = 650;

			for( demos::demo_usercmd_t& command : early.m_commands )
				command.m_command.m_buttons = 0;

			early.m_commands.insert( early.m_commands.begin( ) + 50, older );
			check_ticks( good, "unplayed", timed_ticks( early ), { 647 } );

			// without its portal in the host's demo no later than its packet shows.
			check_ticks( good, "untold",
			             timed_ticks( press_run( { { 650, 651 } }, { { 0, 645, 640 }, { 0, 649, 655 } }, { 648 },
			                                     button_attack2, demos::seen_by_orange ) ),
			             { 648 } );
		}

		// late presses, taps, held keys and stalls.
		void check_later_presses( bool& good ) {
			// had late: on 652 by its portal (Vertical Flings' orange 748), else as
			// far between its packets as its command.
			const std::vector< demos::server_tick_t > late{ { 0, 648, 646 }, { 0, 656, 650 } };
			check_ticks( good, "late", timed_ticks( press_run( { { 650, 650 } }, late, { 653 } ) ), { 652 } );
			check_ticks( good, "late, no portal", timed_ticks( press_run( { { 650, 650 } }, late, { } ) ), { 655 } );

			// quick taps stay taps (Paint Rat Maze's orange uses from 1066 on), and a
			// portal is one's only.
			const std::vector< demos::server_tick_t > steady{ { 0, 641, 640 }, { 0, 662, 660 } };
			check_ticks( good, "taps",
			             timed_ticks( press_run( { { 646, 646 }, { 648, 648 }, { 650, 650 } }, steady, { } ) ),
			             { 647, 649, 651 } );
			check_ticks( good, "two taps", timed_ticks( press_run( { { 646, 646 }, { 648, 649 } }, steady, { 647 } ) ),
			             { 646, 649, 650 } );

			// held, the gun fires again for a second portal (Lasers' orange 670).
			check_ticks( good, "held",
			             timed_ticks( press_run( { { 645, 658 } },
			                                     { { 0, 641, 640 }, { 0, 648, 647 }, { 0, 662, 660 } }, { 656 } ) ),
			             { 645, 655, 656, 657, 658, 659 } );

			// two portals in one gap of a stalled connection: each press its own.
			check_ticks( good, "stall",
			             timed_ticks( press_run( { { 645, 645 }, { 668, 668 } }, { { 0, 640, 640 }, { 0, 690, 684 } },
			                                     { 662, 686 } ) ),
			             { 661, 685 } );

			// a key down in the first command isn't a press to move.
			check_ticks( good, "down before",
			             timed_ticks( press_run( { { 600, 604 } }, { { 0, 599, 590 }, { 0, 640, 620 } }, { } ) ),
			             { 600, 601, 602, 603, 604 } );
		}

		// the run's use of entity 20 seen as a button going down at 651.
		demos::press_change_t used_button( ) {
			demos::press_change_t button{ };
			button.m_tick   = 651;
			button.m_entity = 20;
			button.m_kind   = demos::press_kind_t::use;
			button.m_down   = true;

			return button;
		}

		partner_outcome_t used_outcome( ) {
			partner_outcome_t pressed{ };
			pressed.m_kind   = outcome_kind_t::use;
			pressed.m_tick   = 651;
			pressed.m_entity = 20;

			return pressed;
		}

		// what a use is of can be in a later command (Catapult Catch's orange at
		// 565), and comes on its own tick: as far between the packets, else the
		// tick before the host's demo has the button down.
		void check_named_uses( bool& good ) {
			const std::vector< demos::server_tick_t > late{ { 0, 648, 646 }, { 0, 656, 650 } };
			const std::vector< demos::server_tick_t > steady{ { 0, 641, 640 }, { 0, 662, 660 } };
			replay_demo_t                             use = press_run( { { 650, 652 } }, late, { }, button_use );
			use.m_commands[ 52 ].m_command.m_used         = 20;

			use.m_packets = steady;
			check_use( good, "use", use, { 651, 652, 653 }, 653 );
			const demos::press_change_t button = used_button( );
			take_presses( use, { button } );
			use.m_outcomes = { used_outcome( ) };

			// the press is nearer: the name can come after the use (Tbeam Drill's blue at 782).
			check_use( good, "use of a button", use, { 650, 651, 652 }, 652 );
			replay_demo_t held              = use;
			held.m_host_presses[ 0 ].m_tick = 654;
			held.m_outcomes[ 0 ].m_tick     = 654;
			check_use( good, "use while held", held, { 651, 652, 653 }, 653 );
			use.m_commands[ 50 ].m_command.m_used = 20;
			use.m_commands[ 52 ].m_command.m_used = 0;
			check_use( good, "use on the press", use, { 650, 651, 652 }, 650 );

			// a button the guest saw go down on its packet's tick.
			demos::press_change_t seen = button;
			seen.m_tick                = 662;
			use.m_presses              = { seen };
			take_presses( use, { button } );
			good = good && use.m_presses[ 0 ].m_tick == 651;
		}

		// more uses: again, unnamed, and of things that aren't buttons.
		void check_other_uses( bool& good ) {
			const std::vector< demos::server_tick_t > steady{ { 0, 641, 640 }, { 0, 662, 660 } };
			const demos::press_change_t               button  = used_button( );
			partner_outcome_t                         pressed = used_outcome( );

			// pressed again right after what the first press uses came.
			replay_demo_t again = press_run( { { 650, 652 }, { 654, 655 } }, steady, { }, button_use );
			again.m_commands[ 52 ].m_command.m_used = 20;
			take_presses( again, { button } );
			again.m_host_presses[ 0 ].m_tick = pressed.m_tick = 655;
			again.m_outcomes                                  = { pressed };
			check_use( good, "use, then a press", again, { 651, 652, 653, 654, 656 }, 654 );

			// a button that no command names, in the packets of one that is named.
			replay_demo_t other = press_run( { { 649, 649 }, { 652, 652 } }, steady, { }, button_use );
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
			check_use( good, "use of two", other, { 650, 654 }, 650 );

			// a lever.
			replay_demo_t lever                     = press_run( { { 650, 650 } }, steady, { }, button_use );
			lever.m_commands[ 50 ].m_command.m_used = 20;
			gate_t moved{ };
			moved.m_kind   = gate_kind_t::mover;
			moved.m_open   = 654;
			moved.m_entity = 20;
			moved.m_seen   = demos::seen_by_blue;
			lever.m_gates  = { moved };
			check_use( good, "lever", lever, { 653 }, 653 );
		}

		// cubes picked up and dropped, and a guest's use ahead of its packet.
		void check_taken_uses( bool& good ) {
			const std::vector< demos::server_tick_t > steady{ { 0, 641, 640 }, { 0, 662, 660 } };

			// a cube picked up and dropped, which no command names.
			replay_demo_t  cube = press_run( { { 648, 649 }, { 656, 656 } }, steady, { }, button_use );
			demos::taken_t taken{ };
			taken.m_entity    = 20;
			taken.m_tick      = 648;
			taken.m_dropped   = 660;
			cube.m_host_taken = { taken };
			check_use( good, "cube", cube, { 647, 648, 659 }, -1 );

			// picked up without a press just before the press that drops it (Industrial Fan's orange at 1469).
			replay_demo_t drop                     = press_run( { { 656, 656 } }, steady, { }, button_use );
			drop.m_commands[ 56 ].m_command.m_used = 20;
			drop.m_host_taken                      = { taken };
			drop.m_host_taken[ 0 ].m_tick          = 652;
			drop.m_host_taken[ 0 ].m_dropped       = 658;
			check_use( good, "drop", drop, { 657 }, 657 );

			// a guest's use on a tick of its own after the packet that already had it.
			replay_demo_t ahead = press_run( { { 650, 650 } }, { { 0, 645, 640 }, { 0, 649, 655 } }, { }, button_use );
			ahead.m_presses     = { used_button( ) };
			ahead.m_presses[ 0 ].m_tick     = 648;
			ahead.m_presses[ 0 ].m_position = { 50.0f, 0.0f, eye_height };
			ahead.m_run_start               = 600;
			std::vector< partner_outcome_t > made;
			outcomes_from( ahead, nullptr, made );

			if( made.size( ) != 1 || made[ 0 ].m_tick != 648 ) {
				good = false;
				std::printf( "    press ticks: ahead: %zu outcomes\n", made.size( ) );
			}
		}

		// a guest's presses go on the ticks its server ran them on.
		bool test_press_ticks( ) {
			bool good = true;
			check_early_presses( good );
			check_later_presses( good );
			check_named_uses( good );
			check_other_uses( good );
			check_taken_uses( good );

			if( !good )
				std::printf( "    press ticks: failed\n" );

			return good;
		}

		using places_t = std::vector< demos::object_place_t >;

		demos::object_place_t placed_at( std::int32_t entity, std::int32_t tick, float x, float z ) {
			return { entity,
			         demos::object_event_t::moved,
			         { tick, { x, 0.0f, z }, { }, { 0.0f, 90.0f, 0.0f }, 0, 0, tick } };
		}

		demos::object_place_t object_event( std::int32_t entity, std::int32_t tick, demos::object_event_t what ) {
			return { entity, what, { tick, { }, { }, { }, 0, 0, tick } };
		}

		// the falling cube's height into ticks after it started to fall.
		float fall_height( std::int32_t into ) {
			return std::max( 500.0f - static_cast< float >( into * into ) / 6.0f, 350.0f );
		}

		// a cube seen where it lies, then falling from 650 on with its landing off
		// to the side, and still from 680 on: each demo has every other place.
		void dropped_cube( places_t& own, places_t& others ) {
			own = { placed_at( 20, 600, 0.0f, 500.0f ) };

			for( std::int32_t into = 0; into <= 30; ++into )
				( into % 2 == 0 ? own : others )
				    .push_back( placed_at( 20, 650 + into, static_cast< float >( into ), fall_height( into ) ) );

			own.push_back( placed_at( 20, 681, 30.0f, fall_height( 30 ) ) );

			// thrown by a player from 700 on; and fallen in one's hands, and too little.
			own.push_back( object_event( 20, 690, demos::object_event_t::held ) );
			own.push_back( object_event( 20, 700, demos::object_event_t::dropped ) );

			for( std::int32_t into = 1; into <= 30; ++into )
				own.push_back( placed_at( 20, 700 + into, 0.0f, fall_height( into ) ) );

			own.push_back( placed_at( 21, 731, 0.0f, 500.0f ) );
			own.push_back( placed_at( 21, 733, 0.0f, 450.0f ) );
		}

		// our game's cube 9 while the run's falls replay.
		struct fall_play_t {
			std::int32_t   m_first;  // the server tick ours starts to fall
			std::int32_t   m_taken;  // the tick it is picked up, -1 never
			player_state_t m_runner{ };
			bool           m_lay{ true };  // it is there before it falls
			std::int32_t   m_start{ 1000 };
		};

		// where ours was on each tick from the one it started to fall on.
		std::vector< vector_t > played_fall( const std::vector< partner_fall_t >& falls, const fall_play_t& play ) {
			replay_demo_t demo = walking_run( );
			demo.m_falls       = falls;

			if( play.m_start == starts_later )
				demo.m_run_start = 1080;

			for( partner_fall_t& fall : demo.m_falls ) {
				for( demos::demo_moment_t& place : fall.m_path )
					place.m_tick += play.m_start == starts_later ? 400 : 0;
			}

			hold_rig_t rig( demo, true );
			rig.m_runner = play.m_runner;
			const server_entity_t cube{ "prop_weighted_cube", { 9.0f, 0.0f, 500.0f }, { }, {} };

			if( play.m_lay )
				rig.m_entities[ 9 ] = cube;

			rig.m_replay.start( play.m_start );
			std::vector< vector_t > way;

			for( std::int32_t tick = 1001; tick <= play.m_first + 25; ++tick ) {
				if( tick == play.m_first && !play.m_lay )
					rig.m_entities[ 9 ] = cube;

				if( tick >= play.m_first && way.size( ) < ( play.m_lay ? 3U : 8U ) )
					rig.m_entities[ 9 ].m_position.m_z = fall_height( static_cast< std::int32_t >( way.size( ) ) );

				if( tick == play.m_taken )
					rig.set( 2, "m_hAttachedObject", 9 );

				rig.follow( tick, tick );

				if( tick >= play.m_first )
					way.push_back( rig.m_entities[ 9 ].m_position );
			}

			return way;
		}

		// from a tick on it is that many further along the run's way, never having jumped.
		bool runs_along( const std::vector< vector_t >& way, std::int32_t further, std::size_t eased = 17 ) {
			bool same{ true };

			for( std::size_t into = 3; into < way.size( ); ++into ) {
				const std::int32_t tick = std::min( static_cast< std::int32_t >( into ) + further, 30 );
				const vector_t     run{ static_cast< float >( tick ), 0.0f, fall_height( tick ) };
				same = same && way[ into ].m_x - way[ into - 1 ].m_x < 2.0f &&
				       way[ into - 1 ].m_z - way[ into ].m_z < 20.0f &&
				       ( into < eased || tick == 30 || apart( way[ into ], run ) < 0.1f );
			}

			return same;
		}

		// ours is on the run's way at its height, as fast, near it.
		bool falls_matched( const partner_fall_t& fall ) {
			const vector_t at{ 10.0f, 5.0f, fall_height( 12 ) };

			return fall_tick( fall, at, 4.0f ) == 662 && fall_tick( fall, at, 0.5f ) == -1 &&
			       fall_tick( fall, { 70.0f, 0.0f, at.m_z }, 4.0f ) == -1 &&
			       fall_tick( fall, { 0.0f, 0.0f, 510.0f }, 1.0f ) == -1 &&
			       fall_tick( fall, { 0.0f, 0.0f, 100.0f }, 1.0f ) == -1;
		}

		// ours lies 9 units off and falls straight down 20 ticks later than the
		// run's: it eases onto that one's way; 10 ticks later it is where the run's
		// was by then. one made in the air goes on from its height.
		bool falls_run_along( const std::vector< partner_fall_t >& falls ) {
			const bool same = runs_along( played_fall( falls, { 1070, -1 } ), 0 ) &&
			                  runs_along( played_fall( falls, { 1060, -1 } ), 10 ) &&
			                  runs_along( played_fall( falls, { 1070, -1, { }, false } ), 0, 22 ) &&
			                  runs_along( played_fall( falls, { 1050, -1, { }, true, starts_later } ),
			                              0 );  // over the run's start at 1080

			return same;
		}

		// in a hand it stays there, under the runner it stops, and before the run
		// starts it doesn't fall at the run's time.
		bool falls_left_alone( const std::vector< partner_fall_t >& falls ) {
			const std::vector< vector_t > way  = played_fall( falls, { 1070, -1 } );
			const std::vector< vector_t > held = played_fall( falls, { 1070, 1085 } );

			player_state_t under{ };
			under.m_known      = true;
			under.m_position   = { 15.0f, 0.0f, 340.0f };
			const vector_t met = played_fall( falls, { 1070, -1, under } ).back( );

			const fall_play_t before{ 1020, -1, { }, true, starts_later };
			const bool        early = played_fall( falls, before ).back( ).m_x == 9.0f;

			return early && apart( held.back( ), held[ 15 ] ) == 0.0f && apart( held[ 14 ], way[ 14 ] ) == 0.0f &&
			       met.m_z > 340.0f + player_height;
		}

		// two falls down one shaft: the run's, and one 2 places later and slower.
		replay_demo_t shaft_run( const partner_fall_t& fall ) {
			replay_demo_t  shaft    = walking_run( );
			partner_fall_t near_one = fall, far_one = fall;
			near_one.m_lay = far_one.m_lay = false;
			near_one.m_path.clear( );

			for( std::int32_t into = 0; into <= 20; ++into )
				near_one.m_path.push_back(
				    placed_at( 20, 659 + into, 8.0f, 489.0f - static_cast< float >( into * into ) / 6.0f ).m_place );

			far_one.m_path.erase( far_one.m_path.begin( ), far_one.m_path.begin( ) + 2 );

			for( demos::demo_moment_t& place : far_one.m_path )
				place.m_tick += 100;

			shaft.m_falls = { near_one, far_one };
			return shaft;
		}

		bool fall_is_ours( const hold_rig_t& rig, std::size_t which ) {
			return rig.m_replay.demo( ).m_falls[ which ].m_ours == 9;
		}

		// ours follows the nearer in time of two, though it was first seen further
		// down than the other and slower there; a savestate from before the fall
		// has ours where it lay.
		void play_shaft( const partner_fall_t& fall, bool& nearer, bool& loaded ) {
			hold_rig_t rig( shaft_run( fall ), true );
			rig.m_entities[ 9 ] = server_entity_t{ "prop_weighted_cube", { 0.0f, 0.0f, 500.0f }, { }, {} };
			clock_save_t before{ };
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1050 );
			rig.m_replay.save_clock( before );
			bool far_taken{ };

			for( std::int32_t into = 0; into <= 15; ++into ) {
				if( !fall_is_ours( rig, 0 ) && !far_taken )
					rig.m_entities[ 9 ].m_position.m_z = fall_height( into );

				rig.follow( 1050 + into, 1050 + into );
				far_taken = far_taken || fall_is_ours( rig, 1 );
			}

			nearer                         = fall_is_ours( rig, 0 ) && !far_taken;
			const vector_t rest            = { 0.0f, 0.0f, 500.0f };
			rig.m_entities[ 9 ].m_position = rest;
			rig.m_replay.load_clock( before );
			rig.follow( 1051, 1060 );

			loaded = !fall_is_ours( rig, 0 ) && !fall_is_ours( rig, 1 ) &&
			         apart( rig.m_entities[ 9 ].m_position, rest ) == 0.0f;
		}

		// what a dropper lets fall: which of the run's objects fell by themselves,
		// and ours on the same way from the tick it starts to fall.
		bool test_falls( ) {
			places_t own, others;
			dropped_cube( own, others );
			std::vector< partner_fall_t > falls;
			falls_from( own, others, falls );

			// one fall is found: the cube's own.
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

			// then ours replayed.
			const bool matched    = falls_matched( falls[ 0 ] );
			const bool same       = falls_run_along( falls );
			const bool left_alone = falls_left_alone( falls );
			bool       nearer{ }, loaded{ };
			play_shaft( falls[ 0 ], nearer, loaded );

			if( !( matched && same && left_alone && nearer && loaded ) )
				std::printf( "    falls: matched %d same %d left alone %d nearer %d loaded %d\n", matched, same,
				             left_alone, nearer, loaded );

			return matched && same && left_alone && nearer && loaded;
		}

		// a player falling feet first at the floor.
		player_state_t falling_player( ) {
			player_state_t falling{ };
			falling.m_known    = true;
			falling.m_position = { 0.0f, 0.0f, 40.0f };
			falling.m_velocity = { 0.0f, 0.0f, -600.0f };

			return falling;
		}

		// who counts as going into a floor portal.
		bool going_into_judged( ) {
			const vector_t       floor{ 0.0f, 0.0f, 0.0f };
			const player_state_t falling = falling_player( );
			player_state_t       rising  = falling;
			rising.m_velocity            = { 0.0f, 0.0f, 600.0f };
			player_state_t far           = falling;
			far.m_position               = { 0.0f, 0.0f, 200.0f };

			// Doors' blue at 562, its feet in orange's floor portal 2.
			player_state_t doors{ };
			doors.m_known    = true;
			doors.m_position = { -9789.7f, -982.0f, -33.8f };
			doors.m_velocity = { -262.7f, -1.7f, -302.6f };
			const vector_t doors_portal{ -9788.8f, -992.0f, 0.0f };

			return going_into( falling, floor ) && !going_into( rising, floor ) && !going_into( far, floor ) &&
			       going_into( doors, doors_portal ) && !going_into( player_state_t{ }, floor );
		}

		// a run with orange's portal 2 shot at its 650 (a tick's press), the run's
		// portal landing at landing (-1 none heard) and its player going through it
		// at needed.
		replay_demo_t shot_run( std::int32_t landing, std::int32_t needed ) {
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
		}

		// the other player and the pair when the shot is made.
		struct shot_case_t {
			player_state_t m_other;
			std::int32_t   m_through;  // the tick they are through the other portal
			bool           m_placed{ true };
			std::int32_t   m_landing{ -1 };
			std::int32_t   m_needed{ -1 };
			bool           m_exact{ };
		};

		// the ticks the shot was fired on; marked is cleared unless the run's
		// portal knows the tick its shot was made on.
		std::vector< std::int32_t > shot_ticks( const shot_case_t& one, bool& marked ) {
			const vector_t floor{ 0.0f, 0.0f, 0.0f };
			hold_rig_t     rig( shot_run( one.m_landing, one.m_needed ) );
			rig.m_replay.set_exact( one.m_exact );
			rig.m_replay.start( 1000 );

			if( one.m_placed )
				rig.m_replay.portal( { 0, 0, { 500.0f, 0.0f, 0.0f }, 1001 } );

			rig.m_replay.portal( { 0, 1, floor, 1001 } );

			// through: out of the other portal, away from it.
			player_state_t gone = one.m_other;
			gone.m_position     = { 500.0f, 0.0f, 0.0f };
			gone.m_velocity     = { 0.0f, 0.0f, 600.0f };
			std::vector< std::int32_t > fired;

			for( std::int32_t tick = 1045; tick <= 1060; ++tick ) {
				rig.m_replay.watch( tick < one.m_through ? one.m_other : gone );
				const player_command_t made = rig.command( tick );

				// a batch's older command again
				const player_command_t again = rig.command( tick );

				if( ( made.m_buttons & button_attack2 ) != 0 && ( again.m_buttons & button_attack2 ) != 0 &&
				    made.m_angles.m_y == 50.0f )
					fired.push_back( tick );
			}

			const std::int32_t shot = fired.empty( ) ? -1 : rig.m_replay.run_tick( fired[ 0 ] );
			marked                  = marked && ( one.m_landing < 0 ||
                                 ( !fired.empty( ) && rig.m_replay.demo( ).m_outcomes[ 0 ].m_shot == shot ) );

			return fired;
		}

		// a shot of its own waits while the other player is going into its pair,
		// until they are through or shot_wait_most ticks; then fired with the run's
		// view. with the other player clear, or a pair not both placed, it goes at once.
		bool test_shot_waits( ) {
			const bool           judged  = going_into_judged( );
			const player_state_t falling = falling_player( );
			player_state_t       far     = falling;
			far.m_position               = { 0.0f, 0.0f, 200.0f };

			// going into the portal that stays (portal 1): out of the new one,
			// which lands no earlier than the run's (Infinifling's 761), and
			// fires at once when the run's lands on the next tick (Lasers').
			player_state_t staying = falling;
			staying.m_position     = { 500.0f, 0.0f, 40.0f };
			bool       marked      = true;
			const auto through     = shot_ticks( { falling, 1052 }, marked );
			const auto capped      = shot_ticks( { falling, 1100 }, marked );
			const auto clear       = shot_ticks( { far, 1100 }, marked );
			const auto unplaced    = shot_ticks( { falling, 1100, false }, marked );
			const auto stays       = shot_ticks( { staying, 1100 }, marked );
			const auto lands       = shot_ticks( { staying, 1100, true, 653 }, marked );
			const auto next        = shot_ticks( { staying, 1100, true, 651 }, marked );

			// its own step through the portal ends the wait (Funnel Catch's 713).
			const auto needed  = shot_ticks( { falling, 1100, true, 651, 654 }, marked );
			const auto at_once = shot_ticks( { falling, 1100, true, 651, 653 }, marked );

			// Exact waits for nobody.
			const auto on_run = shot_ticks( { falling, 1100, true, 651, -1, true }, marked );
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

		// the ball it catches at 690 flies from 630, 10 units a tick (600 a second)
		// along -y, a packet every 3 ticks.
		partner_held_t flying_ball( ) {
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

			return ball;
		}

		// our game's ball, entity 50, and what moved it.
		struct flight_world_t {
			vector_t     m_ball{ };
			std::int32_t m_moves{ };
			std::int32_t m_moved_at{ -1 };
			vector_t     m_velocity{ };
		};

		bool flight_entity( void* context, std::int32_t index, server_entity_t& entity ) {
			if( index != 50 )
				return false;

			entity            = { };
			entity.m_class    = "prop_weighted_cube";
			entity.m_name     = "Ball_Fake";
			entity.m_position = static_cast< flight_world_t* >( context )->m_ball;

			return true;
		}

		bool flight_move( void* context, std::int32_t index, const vector_t* position, const vector_t*,
		                  const vector_t* moved ) {
			auto& game = *static_cast< flight_world_t* >( context );

			if( index != 50 || !position || !moved )
				return false;

			game.m_ball     = *position;
			game.m_velocity = *moved;
			++game.m_moves;

			return true;
		}

		// the run's catch played with ours starting at this place.
		void play_flight( const replay_demo_t& demo, const vector_t& ours, flight_world_t& world ) {
			world.m_ball             = ours;
			replay_sources_t sources = idle_sources( &world );
			sources.m_entity         = flight_entity;
			sources.m_move           = flight_move;

			Replay replay;
			replay.set_sources( sources, "test" );
			replay_demo_t played = demo;
			replay.use( played, 0 );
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
		}

		// the WR runs (P2SR_TEST_DEMOS): Bridge Testing's ball_fake, caught by
		// orange at 1724, has a named flight to put ours on.
		bool world_record_ball_flies( ) {
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;

			if( folder.empty( ) || !read_board_demo( folder, "129453", probe ) ) {
				std::printf( "    ball flight: the WR run skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return true;
			}

			replay_demo_t run;
			const bool    read = replay_of( folder, "129453", "129454", 1, run );

			const auto caught = std::find_if( run.m_held.begin( ), run.m_held.end( ), []( const partner_held_t& one ) {
				return one.m_from >= 1715 && one.m_from <= 1730;
			} );

			demos::demo_moment_t start{ };
			vector_t             velocity{ };

			const bool flies = read && caught != run.m_held.end( ) && std::strcmp( caught->m_name, "ball_fake" ) == 0 &&
			                   flight_start( run, *caught, start, velocity ) && start.m_tick < caught->m_from;
			if( flies )
				std::printf( "    ball flight: ball_fake caught at %d flies from run tick %d at %.0f %.0f %.0f\n",
				             caught->m_from, start.m_tick, static_cast< double >( start.m_position.m_x ),
				             static_cast< double >( start.m_position.m_y ),
				             static_cast< double >( start.m_position.m_z ) );

			return flies;
		}

		// Bridge Testing's ball comes on a cycle of the map's own, so ours of its
		// name is put on the run's flight where the run's kept flight starts;
		// nothing is moved when ours is there already.
		bool test_ball_flight( ) {
			partner_held_t ball = flying_ball( );
			replay_demo_t  demo = walking_run( );
			demo.m_held         = { ball };

			// the flight is read from the packets, only for a ball with a name.
			demos::demo_moment_t start{ };
			vector_t             velocity{ };
			const bool           started = flight_start( demo, ball, start, velocity ) && start.m_tick == 630 &&
			                     std::fabs( velocity.m_x ) < 0.5f && std::fabs( velocity.m_y + 600.0f ) < 0.5f &&
			                     std::fabs( velocity.m_z ) < 0.5f;
			partner_held_t unnamed = ball;
			unnamed.m_name[ 0 ]    = '\0';
			const bool needs_name  = !flight_start( demo, unnamed, start, velocity );

			// ours waits at the pit's edge, or already flies in step.
			flight_world_t waiting;
			play_flight( demo, { -768.0f, -181.0f, 37.0f }, waiting );
			const bool flown = waiting.m_moves == 1 && waiting.m_moved_at == 630 &&
			                   std::fabs( waiting.m_ball.m_y - 600.0f ) < 0.5f &&
			                   std::fabs( waiting.m_velocity.m_y + 600.0f ) < 0.5f;
			flight_world_t in_step;
			play_flight( demo, { 95.0f, 610.0f, 40.0f }, in_step );
			const bool left_alone = in_step.m_moves == 0;

			const bool runs = world_record_ball_flies( );

			const bool all = started && needs_name && flown && left_alone && runs;
			if( !all )
				std::printf( "    ball flight: started %d named %d flown %d (%d moves at %d) left alone %d runs %d\n",
				             started, needs_name, flown, waiting.m_moves, waiting.m_moved_at, left_alone, runs );

			return all;
		}

		// the run: the lever pressed with use at 640, ours swung at 643, the other
		// player's at 650, and a door at 655 that stays open.
		replay_demo_t levers_run( ) {
			replay_demo_t demo = walking_run( );

			for( demos::demo_usercmd_t& command : demo.m_commands ) {
				if( command.m_tick == 640 )
					command.m_command.m_buttons |= button_use;
			}

			gate_t own     = named( "lever_a-knob", gate_kind_t::mover );
			own.m_open     = 643;
			own.m_close    = 700;
			own.m_position = { 60.0f, 0.0f, 60.0f };

			gate_t other = own;
			copy_text( other.m_name, sizeof( other.m_name ), "lever_b-knob" );
			other.m_open     = 650;
			other.m_close    = 705;
			other.m_position = { 900.0f, 0.0f, 60.0f };

			gate_t door = other;
			copy_text( door.m_name, sizeof( door.m_name ), "exit_door" );
			door.m_open  = 655;
			door.m_close = -1;
			demo.m_gates = { own, other, door };

			return demo;
		}

		// our game's levers 70 and 71: a press (Open) swings ours.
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

		bool lever_entity( void* context, std::int32_t index, server_entity_t& entity ) {
			auto& game = *static_cast< lever_world_t* >( context );

			if( index != 70 && index != 71 )
				return false;

			entity          = { };
			entity.m_class  = "func_door_rotating";
			entity.m_name   = index == 70 ? "lever_a-knob" : "LEVER_B-knob";
			entity.m_angles = { index == 70 ? game.m_own : game.m_other, 180.0f, 0.0f };

			return true;
		}

		bool lever_line( void* context, const char* text ) {
			auto& game = *static_cast< lever_world_t* >( context );

			if( std::strstr( text, "\"lever_a-knob\",\"Open\"" ) ) {
				game.m_presses.push_back( game.m_now );
				game.m_own = 20.0f;
			}

			return true;
		}

		struct lever_case_t {
			std::int32_t m_other_at;       // the run tick the other's lever swings at
			bool         m_own_moves;      // ours swings on its own at 643
			bool         m_held{ false };  // it stands at 645 for 10 ticks
		};

		// the levers' run played into world.
		void play_levers( const replay_demo_t& demo, const lever_case_t& one, lever_world_t& world ) {
			world.m_other_at         = one.m_other_at;
			replay_sources_t sources = idle_sources( &world );
			sources.m_entity         = lever_entity;
			sources.m_run            = lever_line;

			Replay replay;
			replay.set_sources( sources, "test" );
			replay_demo_t played = demo;
			replay.use( played, 0 );

			if( one.m_held )
				replay.hold( 645, 10 );

			replay.start( 1000 );

			for( std::int32_t at = 1000; at <= 1000 + 99; ++at ) {
				world.m_now = replay.player_tick( at );

				if( one.m_own_moves && world.m_now == 643 )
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
		}

		// pressed again only when ours doesn't move, or the other's moves too late.
		bool levers_pressed_again( const replay_demo_t& demo ) {
			lever_world_t in_step;
			play_levers( demo, { 650, true }, in_step );
			lever_world_t stuck;
			play_levers( demo, { 650, false }, stuck );
			lever_world_t late;
			play_levers( demo, { 680, true }, late );

			// standing at 645, the track stops; it is pressed again all the
			// same, its track stopped there.
			lever_world_t waiting;
			play_levers( demo, { 650, false, true }, waiting );

			// with no press of its own (the other robot's levers), none.
			replay_demo_t unpressed = demo;

			for( demos::demo_usercmd_t& recorded : unpressed.m_commands )
				recorded.m_command.m_buttons &= ~button_use;

			lever_world_t watched;
			play_levers( unpressed, { 650, true, true }, watched );
			const bool played = in_step.m_presses.empty( ) && stuck.m_presses.size( ) == 1 &&
			                    stuck.m_presses[ 0 ] == 647 && late.m_presses.size( ) == 1 &&
			                    late.m_presses[ 0 ] >= 680 && late.m_presses[ 0 ] <= 682 &&
			                    waiting.m_presses.size( ) == 1 && waiting.m_presses[ 0 ] >= 645 &&
			                    waiting.m_presses[ 0 ] <= 646 && watched.m_presses.empty( ) && watched.m_last >= 680;
			if( !played ) {
				std::printf( "    press together: in step %zu, stuck %zu at %d, late %zu at %d\n",
				             in_step.m_presses.size( ), stuck.m_presses.size( ),
				             stuck.m_presses.empty( ) ? -1 : stuck.m_presses[ 0 ], late.m_presses.size( ),
				             late.m_presses.empty( ) ? -1 : late.m_presses[ 0 ] );
				std::printf( "    press together: waiting %zu at %d, watched to %d\n", waiting.m_presses.size( ),
				             waiting.m_presses.empty( ) ? -1 : waiting.m_presses[ 0 ], watched.m_last );
			}

			return played;
		}

		// orange presses both of Bridge Testing's end levers, 2b at 1992 and 2a at
		// 2002; blue never uses anything.
		bool bridge_levers_pair( const std::vector< press_pair_t >& pairs ) {
			return pairs.size( ) == 2 && std::strcmp( pairs[ 0 ].m_own.m_name, "lever_2b-push_button_knob" ) == 0 &&
			       std::strcmp( pairs[ 0 ].m_other.m_name, "lever_2a-push_button_knob" ) == 0 &&
			       pairs[ 0 ].m_use == 1992 && !pairs[ 0 ].m_theirs &&
			       std::strcmp( pairs[ 1 ].m_own.m_name, "lever_2a-push_button_knob" ) == 0 &&
			       pairs[ 1 ].m_use == 2002 && !pairs[ 1 ].m_theirs;
		}

		// the WR runs (P2SR_TEST_DEMOS): Bridge Testing's two end levers pair up in
		// orange's demo, and nothing else does.
		bool world_record_levers_pair( ) {
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;

			if( folder.empty( ) || !read_board_demo( folder, "129453", probe ) ) {
				std::printf( "    press together: the WR runs skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return true;
			}

			struct run_t {
				const char*  m_one;
				const char*  m_other;
				std::int32_t m_slot;
			};

			constexpr run_t runs_of[]{ { "184544", "184545", 1 }, { "184545", "184544", 0 }, { "111780", "111781", 1 },
			                           { "111781", "111780", 0 }, { "67591", "67590", 1 },   { "67590", "67591", 0 },
			                           { "156179", "156180", 1 }, { "156180", "156179", 0 }, { "131850", "131849", 1 },
			                           { "131849", "131850", 0 }, { "160257", "160256", 1 }, { "160256", "160257", 0 },
			                           { "95164", "95163", 1 },   { "95163", "95164", 0 },   { "124194", "124195", 1 },
			                           { "124195", "124194", 0 }, { "129453", "129454", 1 }, { "129454", "129453", 0 },
			                           { "85067", "85066", 1 },   { "85066", "85067", 0 } };
			bool            runs = true;

			for( const run_t& one : runs_of ) {
				replay_demo_t run;

				if( !replay_of( folder, one.m_one, one.m_other, one.m_slot, run ) ) {
					std::printf( "    press together: %s not read\n", one.m_one );
					runs = false;
					continue;
				}

				std::vector< press_pair_t > pairs;
				press_pairs( run, pairs );

				const bool orange = std::strcmp( one.m_one, "129453" ) == 0;
				const bool right  = orange ? bridge_levers_pair( pairs ) : pairs.empty( );

				for( const press_pair_t& pair : pairs )
					std::printf( "    press together: %s presses %s at %d (open %d to %d) with %s (open %d to %d)\n",
					             one.m_one, pair.m_own.m_name, pair.m_use, pair.m_own.m_open, pair.m_own.m_close,
					             pair.m_other.m_name, pair.m_other.m_open, pair.m_other.m_close );

				if( !right ) {
					std::printf( "    press together: %s has %zu pairs\n", one.m_one, pairs.size( ) );
					runs = false;
				}
			}

			return runs;
		}

		// presses made together with the other player's: a lever this player
		// pressed pairs with the other's that swung then; the played replay presses
		// again when its own doesn't move, and again when the other's moves too late.
		bool test_press_together( ) {
			const replay_demo_t demo = levers_run( );

			std::vector< press_pair_t > pairs;
			press_pairs( demo, pairs );
			const bool paired = pairs.size( ) == 1 && std::strcmp( pairs[ 0 ].m_own.m_name, "lever_a-knob" ) == 0 &&
			                    std::strcmp( pairs[ 0 ].m_other.m_name, "lever_b-knob" ) == 0 &&
			                    pairs[ 0 ].m_use == 640 && pairs[ 0 ].m_theirs;

			// the line that presses it again; none for a name that would end it.
			std::string command;
			const bool  line = press_command( "lever_a-knob", command ) &&
			                  command == R"(cmd1 script {EntFire("lever_a-knob","Open","",0,null)})" &&
			                  !press_command( "a\"b", command );

			const bool played = levers_pressed_again( demo );
			const bool runs   = world_record_levers_pair( );

			const bool all = paired && line && played && runs;
			if( !all )
				std::printf( "    press together: paired %d line %d played %d runs %d\n", paired, line, played, runs );

			return all;
		}

		// a player's portal does the run's portal's job when it is on its surface
		// and over it, wherever the player's aim put it there.
		bool test_portal_serves( ) {

			// Flings: the wall the partner walks into (blue portal 2, facing +x),
			// and a player's shot 60 units along it.
			gate_t wall       = named( "blue portal 2", gate_kind_t::portal );
			wall.m_portal     = 2;
			wall.m_position   = { -64.0f, -155.1f, 184.0f };
			const bool along  = serves( wall, { -64.0f, -95.0f, 184.0f } );
			const bool beside = !serves( wall, { -64.0f, -219.2f, 184.0f } ) &&
			                    !serves( wall, { -20.0f, -155.1f, 184.0f } );
			const bool above = serves( wall, { -64.0f, -155.1f, 290.0f } ) &&
			                   !serves( wall, { -64.0f, -155.1f, 296.1f } );

			// Lasers: blue's first portal 2 (603), 108 units along the wall
			// from the one the partner goes through (777), isn't it.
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

		// ---- the adaptive clock ------------------------------------------------

		// a link of the walking run blocking at block, made and used there, its
		// gate a door at entity 5.
		// a gate link's is a fizzler: a door the body asks for itself.
		link_t link_at( link_kind_t kind, link_side_t side, std::int32_t block = 650 ) {
			link_t link{ };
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

		replay_demo_t linked_run( std::vector< link_t > links ) {
			replay_demo_t demo = walking_run( );
			demo.m_links       = std::move( links );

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
			// a door the recording's partner loiters before, already open.
			link_t door   = link_at( link_kind_t::gate, link_side_t::wait );
			door.m_loiter = 630;
			hold_rig_t rig( linked_run( { door } ) );
			door_world( rig, 1 );
			const bool started = rig.m_replay.start( 1000 );

			// the track stays on the recording's time.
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
			// a shut door with a lag of 5 ticks.
			link_t door = link_at( link_kind_t::gate, link_side_t::wait );
			door.m_lag  = 5;
			hold_rig_t rig( linked_run( { door } ) );
			door_world( rig, 0 );
			rig.m_replay.start( 1000 );

			// up to its block at full speed, then standing.
			bool full = true, still = true;

			for( std::int32_t tick = 1000; tick <= 1150; ++tick ) {
				rig.follow( tick, tick );
				const double now = rig.m_replay.track( );
				full             = full && ( tick > 1050 || now == 600.0 + ( tick - 1000 ) );
				still            = still && ( tick < 1050 || now == 650.0 );
			}

			const bool stands = full && still && rig.m_replay.track( ) == 650.0 && rig.m_replay.blocked_link( ) == 0 &&
			                    rig.m_replay.waited( ) > 0;

			// the door opens and it goes after its lag.
			rig.m_value = 1;
			rig.follow( 1151, 1155 );
			const bool lagging = rig.m_replay.track( ) == 650.0;
			rig.follow( 1156, 1156 );
			const bool goes = rig.m_replay.track( ) == 651.0 && rig.m_replay.link_states( )[ 0 ].m_free &&
			                  rig.m_replay.link_states( )[ 0 ].m_blocked > 0;

			// a check that stops passing starts the lag over.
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

		// a gate wait is watched from its p, and one whose check holds and is old
		// enough by the time the track gets there doesn't slow it.
		bool test_clock_aging( ) {
			// an open door watched since 610.
			link_t door = link_at( link_kind_t::gate, link_side_t::wait );
			door.m_made = 610;
			door.m_lag  = 40;
			hold_rig_t rig( linked_run( { door } ) );
			door_world( rig, 1 );
			rig.m_replay.start( 1000 );

			// it is old enough and never waited for.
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
		tie_t tie_at( thing_kind_t kind, std::int32_t b, std::int32_t made ) {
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
		replay_demo_t tied_run( std::vector< tie_t > ties ) {
			replay_demo_t demo = walking_run( );
			demo.m_on_ground.assign( 700, true );
			demo.m_ties = std::move( ties );

			return demo;
		}

		// a walk with a jump at 650, in the air to 679, its shot at 655.
		replay_demo_t jumping_run( ) {
			replay_demo_t demo = walking_run( );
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
			// released in the air by the bridge in its way.
			const auto          rig    = released( );
			Replay&             replay = rig->m_replay;
			const std::uint32_t placed = rig->m_placements;
			bool                falls  = placed == 60;
			rig->m_loose.m_position    = { 60.0f, 0.0f, 0.0f };

			// the game carries it down: it stays off its track with no input.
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
			struct case_t {
				std::int32_t m_entity;  // the runner, or a light bridge
				float        m_x;       // where it is then: the track's place at 600 + x
				bool         m_lands;
				double       m_track;
			};

			bool ok = true;

			// each case: blocked for 5 ticks, then free.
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
			// a jump whose landing is on the runner's bridge, seen far away.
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

			// no floor when it gets there: it is released.
			hold_rig_t rig( std::move( demo ) );
			rig.m_runner.m_known    = true;
			rig.m_runner.m_position = { 1000.0f, 1000.0f, 1000.0f };
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1078 );
			rig.m_floor = false;

			std::int32_t tick{ 1079 };
			for( ; tick < 1200 && rig.m_replay.fell( ) == body_reason_t::none; ++tick )
				rig.follow( tick, tick );

			// it stays where it lands until the floor is there.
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
			// a body still on the ground as its jump starts.
			hold_rig_t rig( jumping_run( ) );
			rig.m_runner.m_known    = true;
			rig.m_runner.m_position = { 1000.0f, 1000.0f, 1000.0f };
			rig.m_grounded          = true;
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1050 );

			// the runner in its way: it stands at its takeoff.
			rig.m_in_way = 2;
			rig.follow( 1051, 1060 );
			const bool stands = rig.m_replay.fell( ) == body_reason_t::none &&
			                    rig.m_replay.stand( ) == body_reason_t::runner && rig.m_replay.track( ) == 650.0 &&
			                    rig.m_moved_to.m_x == 50.0f;

			// the way is free and it jumps.
			rig.m_in_way = -1;
			rig.follow( 1061, 1063 );

			if( !stands || rig.m_replay.track( ) != 652.0 )
				std::printf( "    clock not off yet: stands %d, track %.2f\n", stands, rig.m_replay.track( ) );

			return stands && rig.m_replay.track( ) == 652.0;
		}

		// what it stands on goes away, also while a link holds it there: it falls
		// at once, and for good.
		bool test_clock_floor_goes( ) {
			// a link holding it on a bridge.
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

			// the bridge goes: it falls, also when the floor comes back.
			rig.m_floor = false;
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
			// a savestate on the track, and one of a fall.
			hold_rig_t on( jumping_run( ) );
			on.m_replay.start( 1000 );
			on.follow( 1000, 1040 );
			clock_save_t before, fallen;
			on.m_replay.save_clock( before );
			const auto rig          = released( );
			rig->m_loose.m_position = { 60.0f, 0.0f, -500.0f };
			rig->follow( 1061, 1080 );
			rig->m_replay.save_clock( fallen );

			// the first loads on it.
			rig->m_replay.load_clock( before );
			rig->follow( 1041, 1045 );
			const bool plays = rig->m_replay.fell( ) == body_reason_t::none &&
			                   rig->m_replay.stand( ) == body_reason_t::none && rig->m_replay.track( ) == 645.0;

			// the second loads off it.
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

		// a walk with a trip to come at 690 and its portals a unit's line apart.
		replay_demo_t aside_run( ) {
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
		}

		// the runner's pair is up beside the partner's way.
		void aside_world( hold_rig_t& rig ) {
			portal_world( rig, { 0.0f, 100.0f, 0.0f }, { 1000.0f, 0.0f, 0.0f }, true );
		}

		// beside its path: a savestate keeps where it was, a new start doesn't, and Exact
		// is never beside it.
		bool test_clock_aside( ) {
			// beside, kept by a savestate, and back after a new start.
			hold_rig_t rig( aside_run( ) );
			aside_world( rig );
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

			// Exact never goes beside.
			hold_rig_t exact( aside_run( ) );
			aside_world( exact );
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

			// in both modes.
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
			// on time, the link open.
			link_t door   = link_at( link_kind_t::gate, link_side_t::wait );
			door.m_loiter = 630;
			hold_rig_t rig( linked_run( { door } ) );
			door_world( rig, 1 );
			rig.m_replay.start( 1000 );
			const bool rate = on_time( rig, 1000, 1080 ) && rig.m_replay.waited( ) == 0;

			// 30 ticks late: the loitering is skipped up to the block.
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

		// a portal gun or portal of the game's.
		void put_entity( hold_rig_t& rig, std::int32_t index, const server_entity_t& made ) {
			rig.m_entities[ static_cast< std::size_t >( index ) ] = made;
		}

		server_entity_t portal_thing( const char* class_name, std::int32_t linkage, bool second, bool placed,
		                              const vector_t& at ) {
			server_entity_t entity{ };
			entity.m_class    = class_name;
			entity.m_linkage  = linkage;
			entity.m_second   = second;
			entity.m_placed   = placed;
			entity.m_position = at;
			entity.m_weapon   = -1;

			return entity;
		}

		// the runner's portal gun at entity 10 (pair 7), its portals 20 (1)
		// and 21 (2) at one and two; the partner's (pair 8) at 22 and 23.
		void portal_world( hold_rig_t& rig, const vector_t& one, const vector_t& two, bool placed ) {
			door_world( rig, 0 );
			// the two players, holding their guns.
			put_entity( rig, 1, portal_thing( "player", -1, false, placed, { } ) );
			put_entity( rig, 2, portal_thing( "player", -1, false, placed, { } ) );
			rig.m_entities[ 1 ].m_weapon = 11;
			rig.m_entities[ 2 ].m_weapon = 10;

			// the guns, then each one's pair.
			put_entity( rig, 10, portal_thing( "weapon_portalgun", 7, false, placed, { } ) );
			put_entity( rig, 11, portal_thing( "weapon_portalgun", 8, false, placed, { } ) );
			put_entity( rig, 20, portal_thing( "prop_portal", 7, false, placed, one ) );
			put_entity( rig, 21, portal_thing( "prop_portal", 7, true, placed, two ) );
			put_entity( rig, 22, portal_thing( "prop_portal", 8, false, placed, { 0.0f, 500.0f, 0.0f } ) );
			put_entity( rig, 23, portal_thing( "prop_portal", 8, true, placed, { 1000.0f, 500.0f, 0.0f } ) );
		}

		// is a portal of the run's put at wanted, with these portals live and no
		// surface under usable_from along y?
		bool placed_at_spot( const gate_t& gate, const std::vector< vector_t >& live, float usable_from,
		                     const vector_t& wanted ) {
			const auto usable = [ & ]( const vector_t& at ) { return at.m_y >= usable_from; };
			vector_t   place{ };
			const bool found = place_clear( gate, live, usable, place );

			return found && apart( place, wanted ) < 0.1f;
		}

		// where a portal of the run's goes when others are in its place.
		bool test_place_clear( ) {
			gate_t gate     = named( "blue portal 1", gate_kind_t::portal );
			gate.m_position = { 896.0f, 516.3f, -208.7f };
			gate.m_angles   = { 0.0f, 180.0f, 0.0f };
			constexpr vector_t theirs{ 896.0f, 494.8f, -232.9f };
			vector_t           none{ };

			// the run's own place: nothing there, or their portal where the run had it.
			const bool stays = placed_at_spot( gate, { }, -1e6f, gate.m_position ) &&
			                   placed_at_spot( gate, { { 896.0f, 419.2f, -264.0f } }, -1e6f, gate.m_position );

			// Team Retrieval: beside theirs; on its other side, where a third is in the way.
			const bool beside = placed_at_spot( gate, { theirs }, -1e6f, { 896.0f, 559.8f, -208.7f } );
			const bool other  = placed_at_spot( gate, { theirs, { 896.0f, 590.0f, -208.7f } }, -1e6f,
			                                    { 896.0f, 429.8f, -208.7f } );

			// and nowhere when no surface takes it.
			const auto nowhere = []( const vector_t& ) { return false; };
			const bool no_way  = !place_clear( gate, { theirs }, nowhere, none );
			if( !( stays && beside && other && no_way ) )
				std::printf( "    place clear: stays %d beside %d other %d no way %d\n", stays, beside, other, no_way );

			return stays && beside && other && no_way;
		}

		constexpr vector_t spare_place{ 896.0f, 516.3f, -208.7f };  // the run's shot lands here
		constexpr vector_t spare_eye{ 50.0f, 0.0f, 64.0f };
		constexpr vector_t spare_low{ 50.0f, 0.0f, 28.0f };  // the crouched eye

		enum class spare_run_t {
			as_is,
			took,
			moved,
			own_pair,
			over,
			over_needed,
			ducked,
			driven
		};

		// the player's portal in our game and what the run was like.
		struct spare_case_t {
			vector_t    m_theirs;
			bool        m_room{ true };
			bool        m_trips{ true };  // a trip through that pair is to come
			spare_run_t m_run{ spare_run_t::as_is };
		};

		// the first command with the trigger down.
		struct shot_made_t {
			std::uint32_t m_buttons;
			vector_t      m_angles;
		};

		// the run: a trip through orange's pair, its shot at 650.
		replay_demo_t spare_demo( const spare_case_t& one ) {
			const spare_run_t run  = one.m_run;
			replay_demo_t     demo = walking_run( );
			demo.m_gates.assign( 2, named( "orange portal 2", gate_kind_t::portal ) );
			demo.m_gates[ 0 ].m_position = { 896.0f, 419.2f, -264.0f };
			demo.m_gates[ 0 ].m_angles   = { 0.0f, 180.0f, 0.0f };
			demo.m_gates[ 1 ].m_position = { 512.0f, 1058.0f, -375.1f };

			for( gate_t& gate : demo.m_gates ) {
				gate.m_owner = run == spare_run_t::own_pair ? portal_owner( demo.m_robot )
				                                            : 3 - portal_owner( demo.m_robot );
				gate.m_open  = 610;
				gate.m_close = -1;
			}

			if( run == spare_run_t::took || run == spare_run_t::moved ) {
				demo.m_gates.push_back( demo.m_gates[ 0 ] );
				demo.m_gates.back( ).m_owner    = 3 - portal_owner( demo.m_robot );
				demo.m_gates.back( ).m_open     = 620;
				demo.m_gates.back( ).m_close    = run == spare_run_t::took ? 651 : 640;
				demo.m_gates.back( ).m_position = one.m_theirs;
			}

			if( one.m_trips ) {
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
			shot.m_position = spare_place;
			shot.m_angles   = { 0.0f, 180.0f, 0.0f };
			shot.m_needed   = run == spare_run_t::over_needed ? 680 : -1;
			demo.m_outcomes.push_back( shot );

			if( run == spare_run_t::ducked )
				demo.m_runner_states = { { 600, -1.0f, true, true } };

			const vector_t& from = run == spare_run_t::ducked ? spare_low : spare_eye;

			for( std::size_t index = 50; index < 53; ++index ) {
				demo.m_commands[ index ].m_command.m_buttons |= button_attack;
				demo.m_commands[ index ].m_command.m_angles = facing( from, spare_place );
			}

			return demo;
		}

		// the shot the partner makes; ran: the console lines.
		shot_made_t spare_shot( const spare_case_t& one, std::vector< std::string >& ran ) {
			hold_rig_t rig( spare_demo( one ) );
			rig.m_replay.set_gives_way( one.m_run != spare_run_t::driven );
			portal_world( rig, { 512.0f, 963.4f, -377.5f }, one.m_theirs, true );
			rig.m_floor = one.m_room;

			if( one.m_run == spare_run_t::over || one.m_run == spare_run_t::over_needed )
				rig.m_floor_from = -200.0f;

			rig.m_replay.start( 1000 );
			shot_made_t made{ };

			for( std::int32_t tick = 1000; tick < 1090; ++tick ) {
				rig.follow( tick, tick );
				player_command_t command{ };

				if( !rig.m_source( rig.m_source_context, tick, command ) || ( command.m_buttons & button_attack ) == 0 )
					continue;

				if( made.m_buttons == 0 )
					made = { command.m_buttons, command.m_angles };
			}

			ran = rig.m_signals;
			return made;
		}

		// is a shot made, aimed at this place from the standing eye?
		bool aims_at( const shot_made_t& made, const vector_t& at ) {
			return made.m_buttons != 0 && view_apart( made.m_angles, facing( spare_eye, at ) ) < 0.1f;
		}

		// Team Retrieval's blue: its shot at 639 (650 here) lands beside the player's
		// portal in the run and on it in our game, with a trip through that pair to come.
		bool test_spares_portals( ) {
			constexpr vector_t         on{ 896.0f, 494.8f, -232.9f }, off{ 896.0f, 419.2f, -264.0f };
			std::vector< std::string > ran;

			const bool beside = aims_at( spare_shot( { on }, ran ), { 896.0f, 559.8f, -208.7f } );
			const bool as_run = aims_at( spare_shot( { off }, ran ), spare_place ) &&
			                    aims_at( spare_shot( { on, true, false }, ran ), spare_place );

			// no room: as in the run.
			const bool no_room = aims_at( spare_shot( { on, false }, ran ), spare_place );

			// the run's own shot took theirs down there (Funnel Maze's 758); the trip is
			// through its own pair (Maintenance's 1455).
			const bool took = aims_at( spare_shot( { on, true, true, spare_run_t::took }, ran ), spare_place ) &&
			                  aims_at( spare_shot( { on, true, true, spare_run_t::own_pair }, ran ), spare_place );

			// it stood there in the run and a late player hasn't moved it yet; the player the
			// test drives shoots as in the run.
			const bool left = aims_at( spare_shot( { on, true, true, spare_run_t::moved }, ran ), spare_place ) &&
			                  aims_at( spare_shot( { on, true, true, spare_run_t::driven }, ran ), spare_place );

			// only over theirs is room, too far up for its own way through there later.
			constexpr vector_t high{ 896.0f, 494.8f, -190.0f };
			const bool         over = aims_at( spare_shot( { high, true, true, spare_run_t::over }, ran ),
			                                   { 896.0f, 516.3f, -77.0f } ) &&
			                  aims_at( spare_shot( { high, true, true, spare_run_t::over_needed }, ran ), spare_place );

			// crouched, from the crouched eye.
			const shot_made_t ducked   = spare_shot( { on, true, true, spare_run_t::ducked }, ran );
			const vector_t    low_view = facing( spare_low, { 896.0f, 559.8f, -208.7f } );
			const bool        crouched = view_apart( ducked.m_angles, low_view ) < 0.02f;

			if( !( left && over && crouched ) )
				std::printf( "    spares portals: left alone %d over %d crouched %d\n", left, over, crouched );

			if( !( beside && as_run && no_room && took ) )
				std::printf( "    spares portals: beside %d as the run %d no room %d left alone %d\n", beside, as_run,
				             no_room, took );

			return beside && as_run && no_room && took && left && over && crouched;
		}

		// does the runner going through the partner's pair, its first portal at at,
		// let the partner go?
		bool passes_beside( const vector_t& at ) {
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
		}

		// the runner through their pair where it stands beside the recording's: it
		// is the tie's. one on another surface isn't.
		bool test_clock_tie_portals_beside( ) {
			return passes_beside( { 0.0f, 315.4f, 0.0f } ) && !passes_beside( { 40.0f, 315.4f, 0.0f } );
		}

		// one kind of touch: what isn't the partner's, then what is.
		struct touch_case_t {
			const char*  m_what;
			thing_kind_t m_kind;
			void ( *m_wrong )( hold_rig_t& rig );
			void ( *m_right )( hold_rig_t& rig );
		};

		void on_other_ground( hold_rig_t& rig ) {
			rig.set( 2, "m_hGroundEntity", 31 );
		}

		void on_own_bridge( hold_rig_t& rig ) {
			rig.set( 2, "m_hGroundEntity", 30 );
		}

		void over_other_bridge( hold_rig_t& rig ) {
			rig.m_runner.m_grounded = false;
			rig.m_under             = 31;
		}

		void over_own_bridge( hold_rig_t& rig ) {
			rig.m_runner.m_grounded = false;
			rig.m_under             = 30;
		}

		void airborne_near_body( hold_rig_t& rig ) {
			rig.m_runner.m_grounded = false;
			rig.m_runner.m_position = { 90.0f, 0.0f, 0.0f };
		}

		void airborne_on_body( hold_rig_t& rig ) {
			rig.m_runner.m_grounded = false;
			rig.m_runner.m_position = { 83.0f, 0.0f, 0.0f };
		}

		// a bridge and a funnel out of the partner's portals, and one of each out of
		// nothing of theirs.
		void add_projections( hold_rig_t& rig ) {
			rig.m_entities[ 30 ].m_class = rig.m_entities[ 31 ].m_class = "projected_wall_entity";
			rig.m_entities[ 40 ].m_class = rig.m_entities[ 42 ].m_class = "projected_tractor_beam_entity";
			rig.set( 30, "m_hSourcePortal", 22 );
			rig.set( 31, "m_hSourcePortal", -1 );
			rig.set( 40, "m_hSourcePortal", 23 );
			rig.set( 40, "m_hTractorBeamTrigger", 41 );
			rig.set( 42, "m_hSourcePortal", -1 );
			rig.set( 42, "m_hTractorBeamTrigger", 43 );
		}

		// the runner away from everything, on the floor, holding nothing.
		void runner_away( hold_rig_t& rig ) {
			rig.m_runner.m_position = { 1000.0f, 1000.0f, 1000.0f };
			rig.m_runner.m_grounded = true;
			rig.m_under             = -1;
			rig.set( 2, "m_hGroundEntity", 0 );
			rig.set( 2, "m_PortalLocal.m_hTractorBeam", -1 );
			rig.set( 2, "m_hAttachedObject", -1 );
		}

		// standing at 650 for the tie.
		bool stands_for_tie( const hold_rig_t& rig ) {
			return rig.m_replay.track( ) == 650.0 && rig.m_replay.stand( ) == body_reason_t::keep &&
			       rig.m_replay.stand_tie( ) == 0;
		}

		// at 650 the partner keeps the thing until the runner has touched it and is
		// off it again; the same of a thing that isn't the partner's isn't one.
		bool touch_is_kept( const touch_case_t& one ) {
			hold_rig_t rig( tied_run( { tie_at( one.m_kind, 650, 610 ) } ) );
			portal_world( rig, { }, { }, true );
			add_projections( rig );

			runner_away( rig );
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1100 );
			const bool waits = stands_for_tie( rig );

			// touching what isn't theirs.
			one.m_wrong( rig );
			rig.follow( 1101, 1110 );
			const bool not_theirs = rig.m_replay.track( ) == 650.0;

			if( one.m_kind != thing_kind_t::portals )
				runner_away( rig );

			rig.follow( 1111, 1112 );
			const bool still = stands_for_tie( rig );

			// then what is.
			one.m_right( rig );
			rig.follow( 1113, 1120 );

			// a trip and a taken object are done at once; the rest until they are off it.
			const bool at_once = one.m_kind == thing_kind_t::portals || one.m_kind == thing_kind_t::object;
			const bool on      = at_once ? rig.m_replay.track( ) > 650.0 : stands_for_tie( rig );
			runner_away( rig );
			rig.follow( 1121, 1125 );

			const bool goes = rig.m_replay.track( ) > 650.0 && rig.m_replay.stand( ) == body_reason_t::none;
			if( !( waits && not_theirs && still && on && goes ) ) {
				std::printf( "    clock tie touches, %s: waits %d not theirs %d still %d on %d goes %d (%.2f, %s)\n",
				             one.m_what, waits, not_theirs, still, on, goes, rig.m_replay.track( ),
				             body_reason_name( rig.m_replay.stand( ) ) );

				return false;
			}

			return true;
		}

		// each of the runner's touches (Rule 5's table) as our game tells it.
		bool test_clock_tie_touches( ) {
			static constexpr touch_case_t cases[]{
			    { "portals", thing_kind_t::portals,
			      []( hold_rig_t& rig ) { rig.m_runner.m_position = { 0.0f, 500.0f, 0.0f }; },
			      []( hold_rig_t& rig ) { rig.m_runner.m_position = { 1000.0f, 500.0f, 0.0f }; } },
			    { "bridge", thing_kind_t::bridge, on_other_ground, on_own_bridge },
			    { "bridge, in the air", thing_kind_t::bridge, over_other_bridge, over_own_bridge },
			    { "funnel", thing_kind_t::funnel,
			      []( hold_rig_t& rig ) { rig.set( 2, "m_PortalLocal.m_hTractorBeam", 43 ); },
			      []( hold_rig_t& rig ) { rig.set( 2, "m_PortalLocal.m_hTractorBeam", 41 ); } },
			    { "gate", thing_kind_t::gate,
			      []( hold_rig_t& rig ) { rig.m_runner.m_position = { 400.0f, 0.0f, 0.0f }; },
			      []( hold_rig_t& rig ) { rig.m_runner.m_position = tie_gate; } },
			    { "body", thing_kind_t::body, []( hold_rig_t& rig ) { rig.set( 2, "m_hGroundEntity", 3 ); },
			      []( hold_rig_t& rig ) { rig.set( 2, "m_hGroundEntity", 1 ); } },
			    { "body, in the air", thing_kind_t::body, airborne_near_body, airborne_on_body },
			    { "object", thing_kind_t::object, []( hold_rig_t& rig ) { rig.set( 2, "m_hAttachedObject", 8 ); },
			      []( hold_rig_t& rig ) { rig.set( 2, "m_hAttachedObject", 7 ); } },
			};

			bool ok = true;

			for( const touch_case_t& one : cases )
				ok = touch_is_kept( one ) && ok;

			return ok;
		}

		// where the runner is each time through the partner's pair.
		void through_pair( hold_rig_t& rig, std::int32_t tick ) {
			rig.m_runner.m_position = { 0.0f, 500.0f, 0.0f };
			rig.follow( tick, tick );
			rig.m_runner.m_position = { 1000.0f, 500.0f, 0.0f };
			rig.follow( tick + 1, tick + 1 );
		}

		// the runner's shot takes a portal of its pair down: nothing to keep. one that
		// never was up is still to come.
		bool pair_taken_down( bool was_up ) {
			hold_rig_t taken( tied_run( { tie_at( thing_kind_t::portals, 650, 610 ) } ) );
			portal_world( taken, { }, { }, was_up );
			taken.m_replay.start( 1000 );
			taken.follow( 1000, 1080 );
			const bool stood = taken.m_replay.track( ) == 650.0 && taken.m_replay.stand( ) == body_reason_t::keep;
			taken.m_entities[ 23 ].m_placed = false;
			taken.follow( 1081, 1090 );

			return stood && ( taken.m_replay.track( ) > 655.0 ) == was_up;
		}

		// a keep of its pair for two trips, with the door's link where it stands
		// too: each holds it alone. a savestate puts back how far the runner was. a
		// field the game hasn't keeps nothing.
		bool test_clock_tie_keep( ) {
			// two trips to keep its pair for, and a shut door's link.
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

			// one trip and the door opening: still tied.
			through_pair( rig, 1101 );
			rig.set( 5, "m_nSequence", 1 );
			rig.follow( 1103, 1110 );
			const bool tied = replay.track( ) == 650.0 && replay.stand( ) == body_reason_t::keep &&
			                  replay.link_states( )[ 0 ].m_free;
			clock_save_t save;
			replay.save_clock( save );

			// the second trip frees it.
			through_pair( rig, 1111 );
			rig.follow( 1113, 1120 );
			const bool freed = replay.track( ) > 655.0;

			// a load puts the count back.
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

			// a field the game hasn't keeps nothing.
			hold_rig_t unread( tied_run( { tie_at( thing_kind_t::funnel, 650, 610 ) } ) );
			portal_world( unread, { }, { }, true );
			unread.m_replay.start( 1000 );
			unread.follow( 1000, 1080 );
			const bool nothing = unread.m_replay.track( ) == 680.0;

			// a pair taken down.
			const bool gone = pair_taken_down( true ) && pair_taken_down( false );
			if( !( tied && freed && loaded && again && linked && nothing && gone ) )
				std::printf(
				    "    clock tie keep: tied %d freed %d loaded %d again %d linked %d unread %d (%.2f) gone %d\n",
				    tied, freed, loaded, again, linked, nothing, unread.m_replay.track( ), gone );

			return tied && freed && loaded && again && linked && nothing && gone;
		}

		// late behind a link, it skips its loitering before the next up to a tie on
		// the way, not past it.
		bool test_clock_tie_loitering( ) {
			// a late press, a tie, then a gate with a loitering.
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

			// freed late, it skips up to the tie only.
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
			bool ok = true;

			// the run drops object 7, with and without a tie for it.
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
			// a door's sequence.
			hold_rig_t door( linked_run( { link_at( link_kind_t::gate, link_side_t::wait ) } ) );
			door_world( door, 0 );
			const bool by_value = stands_then_goes( door, [ & ] { door.m_value = 1; }, "gate wait by value" );

			// a fizzler's m_bDisabled.
			link_t fizzler              = link_at( link_kind_t::gate, link_side_t::wait );
			fizzler.m_gates[ 0 ].m_prop = gate_prop_t::disabled;
			hold_rig_t field( linked_run( { fizzler } ) );
			door_world( field, 0 );
			field.m_field = "m_bDisabled";
			const bool by_disabled =
			    stands_then_goes( field, [ & ] { field.m_value = 1; }, "gate wait by m_bDisabled" );

			// a field the game hasn't.
			hold_rig_t unreadable( linked_run( { link_at( link_kind_t::gate, link_side_t::wait ) } ) );
			door_world( unreadable, 0 );
			unreadable.m_field = "m_bSomethingElse";
			unreadable.m_replay.start( 1000 );

			const bool never = on_time( unreadable, 1000, 1080 ) && unreadable.m_replay.waited( ) == 0;
			if( !never )
				std::printf( "    gate wait unreadable: %.2f\n", unreadable.m_replay.track( ) );

			return by_value && by_disabled && never;
		}

		// a rig standing at this link, the door shut.
		std::unique_ptr< hold_rig_t > rig_at_link( const link_t& link ) {
			auto rig = std::make_unique< hold_rig_t >( linked_run( { link } ) );
			door_world( *rig, 0 );

			return rig;
		}

		// a group's press is heard from its parts.
		bool press_heard_goes( ) {
			link_t group       = link_at( link_kind_t::press, link_side_t::wait );
			group.m_gates[ 0 ] = named( "", gate_kind_t::door );
			copy_text( group.m_target, "manager" );
			auto heard = rig_at_link( group );
			bool part  = true;

			const auto free = [ & ] {
				// a part undone isn't one.
				heard->m_replay.heard( "manager", "SetStateATrue", "", 1100 );
				heard->m_replay.heard( "manager", "SetStateAFalse", "", 1100 );
				heard->m_replay.heard( "manager", "SetValue", "1", 1100 );
				heard->m_replay.heard( "manager", "SetValue", "0", 1100 );
				heard->follow( 1151, 1151 );
				part = heard->m_replay.track( ) == 650.0;
				heard->m_replay.heard( "manager", "SetStateATrue", "", 1152 );
			};

			const bool goes = stands_then_goes( *heard, free, "press heard" );

			return goes && part;
		}

		// presses (the runner's part heard, or the partner first), objects and
		// readies: each stands, then goes.
		bool test_clock_link_kinds( ) {
			const vector_t place{ 300.0f, 0.0f, 0.0f };

			bool all = press_heard_goes( );

			// a press the partner gets to before the runner's part.
			link_t first        = link_at( link_kind_t::press, link_side_t::wait );
			first.m_place       = place;
			first.m_reach       = 10.0f;
			auto       pressed  = rig_at_link( first );
			const auto to_press = [ & ] { pressed->m_runner.m_position = { 320.0f, 0.0f, 0.0f }; };
			all                 = stands_then_goes( *pressed, to_press, "press, the partner first" ) && all;

			// an object brought to its place.
			link_t object      = link_at( link_kind_t::object, link_side_t::wait );
			object.m_place     = place;
			auto       brought = rig_at_link( object );
			const auto bring   = [ & ] {
                brought->m_entities[ 7 ].m_class    = "prop_weighted_cube";
                brought->m_entities[ 7 ].m_position = place;
			};

			all = stands_then_goes( *brought, bring, "object" ) && all;

			// a gate the runner has to be ready at.
			link_t ready        = link_at( link_kind_t::gate, link_side_t::ready );
			ready.m_made        = 610;
			ready.m_place       = place;
			ready.m_reach       = 10.0f;
			auto       readied  = rig_at_link( ready );
			const auto to_ready = [ & ] { readied->m_runner.m_position = { 305.0f, 0.0f, 0.0f }; };
			all                 = stands_then_goes( *readied, to_ready, "gate ready" ) && all;

			return all;
		}

		// a savestate saved standing puts the track and links back; start clears them.
		bool test_clock_savestates( ) {
			// saved standing at a shut door.
			hold_rig_t saved( linked_run( { link_at( link_kind_t::gate, link_side_t::wait ) } ) );
			door_world( saved, 0 );
			saved.m_replay.start( 1000 );
			saved.follow( 1000, 1150 );
			clock_save_t save;
			saved.m_replay.save_clock( save );
			const std::int32_t blocked = saved.m_replay.link_states( )[ 0 ].m_blocked;

			// it goes on, and the load puts it back.
			saved.m_value = 1;
			saved.follow( 1151, 1170 );
			const bool on_after = saved.m_replay.track( ) > 660.0;
			saved.m_replay.load_clock( save );
			const bool loaded = on_after && saved.m_replay.track( ) == 650.0 &&
			                    !saved.m_replay.link_states( )[ 0 ].m_free &&
			                    saved.m_replay.link_states( )[ 0 ].m_blocked == blocked && blocked > 0;

			// a new start clears the links.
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
			// a shut door, which Exact ignores.
			link_t door   = link_at( link_kind_t::gate, link_side_t::wait );
			door.m_loiter = 630;
			hold_rig_t rig( linked_run( { door } ) );
			door_world( rig, 0 );
			rig.m_runner.m_position = { 45.0f, 0.0f, 0.0f };
			Replay& replay          = rig.m_replay;
			replay.set_exact( true );
			const bool next = !replay.exact( );
			replay.start( 1000 );
			const bool exact = next && replay.exact( );

			// one tick a tick, the signal at 1030.
			bool pinged = true;

			for( std::int32_t tick = 1000; tick <= 1099; ++tick ) {
				rig.follow( tick, tick );
				pinged = pinged && rig.m_signals.size( ) == ( tick >= 1030 ? 1u : 0u );
			}

			// then the last command, and the end.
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

		// Turret Ninja's world record (P2SR_TEST_DEMOS): orange holds the reflection cube in a
		// laser's beam, struck on its thinks at 1007 and 1010; only the host's packets say so.
		bool test_world_record_laser_strikes( ) {
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::string       probe;

			if( folder.empty( ) || !read_board_demo( folder, "97172", probe ) ) {
				std::printf( "    world record laser strikes: skipped (P2SR_TEST_DEMOS has no board demos)\n" );
				return true;
			}

			replay_demo_t orange;
			const bool    read = replay_of( folder, "97172", "97171", 1, orange );
			strikes_on_held( orange.m_strikes, orange.m_held );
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

		// a strike on what the run held comes on our laser's think as on the run's: whatever
		// our laser's phase, the track plays 679 just before one, at most 2 ticks later.
		bool test_clock_laser_phase( ) {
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

		// a walk with one required item of the body's from tick from to to.
		replay_demo_t body_run( body_item_kind_t kind, std::int32_t from, std::int32_t to ) {
			replay_demo_t demo = walking_run( );
			demo.m_on_ground.assign( 700, true );

			body_item_t item{ };
			item.m_kind    = kind;
			item.m_verdict = body_verdict_t::required;
			item.m_tick    = from;
			item.m_until   = to;
			demo.m_items.push_back( item );

			return demo;
		}

		// what is done to the game from the start, at 650, and at our 1151.
		struct body_world_t {
			void ( *m_world )( hold_rig_t& );
			void ( *m_block )( hold_rig_t& );
			void ( *m_free )( hold_rig_t& );
		};

		// does the partner stand at 650 for this reason, given no commands, until
		// free, and go on then?
		bool body_stands( replay_demo_t demo, body_reason_t reason, const body_world_t& game ) {
			auto rig                 = std::make_unique< hold_rig_t >( std::move( demo ) );
			rig->m_runner.m_known    = true;
			rig->m_runner.m_position = { 1000.0f, 1000.0f, 1000.0f };
			game.m_world( *rig );
			bool ok = rig->m_replay.start( 1000 ) && on_time( *rig, 1000, 1049 );

			// blocked at 650.
			game.m_block( *rig );
			rig->follow( 1050, 1150 );
			ok = ok && rig->m_replay.track( ) == 650.0 && rig->m_replay.stand( ) == reason &&
			     rig->m_replay.stood( ) > 90 && rig->command( 1151 ).m_forward == 0.0f;

			// free again at our 1151.
			game.m_free( *rig );
			rig->follow( 1151, 1151 );
			ok = ok && rig->m_replay.stand( ) == body_reason_t::none && rig->command( 1152 ).m_forward == 1.0f;
			rig->follow( 1152, 1152 );
			ok = ok && rig->m_replay.track( ) > 650.0;

			if( !ok )
				std::printf( "    clock body: %s fails (%s, track %.2f)\n", body_reason_name( reason ),
				             body_reason_name( rig->m_replay.stand( ) ), rig->m_replay.track( ) );

			return ok;
		}

		void leave_world( hold_rig_t& ) {
		}

		void runner_in_way( hold_rig_t& rig ) {
			rig.m_in_way = 2;
		}

		void clear_way( hold_rig_t& rig ) {
			rig.m_in_way = -1;
		}

		void bridge_in_way( hold_rig_t& rig ) {
			rig.m_entities[ 9 ].m_class = "projected_wall_entity";
			rig.m_in_way                = 9;
			rig.m_replay.portal( { } );  // a placed portal has them looked for at once
		}

		void take_floor( hold_rig_t& rig ) {
			rig.m_floor = false;
		}

		void give_floor( hold_rig_t& rig ) {
			rig.m_floor = true;
		}

		// the door shut: the part of it that collides is in the way.
		void shut_door( hold_rig_t& rig ) {
			door_world( rig, 0 );
			rig.m_entities[ 6 ].m_class = "phys_bone_follower";
			rig.m_in_way                = 6;
		}

		void open_door( hold_rig_t& rig ) {
			rig.m_value  = 1;
			rig.m_in_way = -1;
		}

		// a walk past a door the run's partner saw open at 651.
		replay_demo_t door_run( ) {
			replay_demo_t door = body_run( body_item_kind_t::gate, 651, 680 );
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

			return door;
		}

		// what the partner's body stands for, each before its step from 650 (the
		// clock shows the recording's 650) and gone at our 1151: the partner
		// goes on that tick, and is given no commands before.
		bool test_clock_body( ) {
			// the runner or a bridge in its way (nothing its path needs before its
			// end), or its floor gone.
			const replay_demo_t walk = body_run( body_item_kind_t::floor, 699, 699 );

			const bool runner = body_stands( walk, body_reason_t::runner, { leave_world, runner_in_way, clear_way } );
			const bool bridge = body_stands( walk, body_reason_t::bridge, { leave_world, bridge_in_way, clear_way } );
			const bool floor  = body_stands( body_run( body_item_kind_t::floor, 651, 699 ), body_reason_t::floor,
			                                 { leave_world, take_floor, give_floor } );

			// the door, on the step or before a jump.
			replay_demo_t      door = door_run( );
			const body_world_t shut{ shut_door, leave_world, open_door };
			const bool         leaf = body_stands( door, body_reason_t::door, shut );

			for( std::size_t tick = 651; tick < 690; ++tick )
				door.m_on_ground[ tick ] = false;

			door.m_flights.push_back( { 650, 690, 0, 1 } );
			const bool jump = body_stands( door, body_reason_t::door, shut );

			// without a sweep there is no body: the run on its own time.
			hold_rig_t without( door );
			without.m_trace  = false;
			const bool exact = without.m_replay.start( 1000 ) && without.m_replay.exact( ) &&
			                   on_time( without, 1000, 1080 );

			return runner && bridge && floor && leaf && jump && exact;
		}

		bool fires( hold_rig_t& rig, std::int32_t tick ) {
			return ( rig.command( tick ).m_buttons & button_attack ) != 0;
		}

		// the frame's steps from 1055 given, and the last one asked for twice.
		bool fires_frame( hold_rig_t& rig, std::int32_t frame ) {
			bool fired = false;

			for( std::int32_t tick = 1055; tick <= 1054 + frame; ++tick )
				fired = fires( rig, tick );

			return fired && fires( rig, 1054 + frame );  // the engine asks twice for one tick
		}

		// a frame of this many steps, its last one with a shot and our floor gone.
		bool command_once( std::int32_t frame ) {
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

			// given, then the step fails.
			const bool first = fires_frame( rig, frame );
			rig.m_floor      = false;
			rig.follow( 1054 + frame, 1054 + frame );
			const bool stood = rig.m_replay.track( ) == 655.0 && rig.m_replay.stand( ) == body_reason_t::floor;

			// the floor comes back: not fired again.
			rig.m_floor = true;
			bool again  = false;

			for( std::int32_t tick = 1055 + frame; tick < 1070; ++tick ) {
				again = again || fires( rig, tick );
				rig.follow( tick, tick );
			}

			// but again from a loaded clock.
			const bool went = rig.m_replay.track( ) > 660.0 && rig.command( 1070 ).m_forward == 1.0f;
			rig.m_replay.load_clock( save );
			rig.follow( 1054, 1054 );
			const bool loaded = fires_frame( rig, frame );

			if( !( first && stood && !again && went && loaded ) )
				std::printf( "    clock command once (%d a frame): first %d stood %d again %d went %d loaded %d\n",
				             frame, first, stood, again, went, loaded );

			return first && stood && !again && went && loaded;
		}

		// a walk through a pair at 655.
		replay_demo_t trip_run( const vector_t& entry, const vector_t& exit ) {
			replay_demo_t demo = walking_run( );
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

			return demo;
		}

		// where the track is at our 1060 when the pair goes after our tick gone.
		double track_without_pair( std::int32_t gone ) {
			const vector_t entry{ 55.0f, 0.0f, 50.0f }, exit{ 500.0f, 0.0f, 50.0f };
			hold_rig_t     rig( trip_run( entry, exit ) );
			portal_world( rig, entry, exit, true );
			rig.m_replay.start( 1000 );
			rig.follow( 1000, gone );
			rig.m_entities[ 20 ].m_placed = rig.m_entities[ 21 ].m_placed = false;
			rig.follow( gone + 1, 1060 );

			return rig.m_replay.track( );
		}

		// a track tick's command is given once: when the second step of two run in
		// one frame fails after our game ran both, its shot isn't fired again as
		// the partner goes on; a loaded clock fires it again. a step that was
		// free as its command was given is taken.
		bool test_clock_command_once( ) {
			bool ok = true;

			for( const std::int32_t frame : { 1, 2 } )
				ok = command_once( frame ) && ok;

			// its own shot on that tick may move its pair before the step is played
			// (Bridge Gels).
			const bool goes = track_without_pair( 1054 ) == 660.0 && track_without_pair( 1053 ) == 654.0;

			if( !goes )
				std::printf( "    clock command once: with its pair gone %.2f, before %.2f\n",
				             track_without_pair( 1054 ), track_without_pair( 1053 ) );

			return ok && goes;
		}

		// nothing on the per tick path allocates: 1000 ticks standing at a link and
		// two ties, read in our game.
		bool test_clock_no_allocation( ) {
			// standing at a link and two ties.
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

			// 1000 ticks without one allocation.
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
