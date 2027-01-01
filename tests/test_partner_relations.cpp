#include "demo_files/demo_carriers.h"
#include "demo_files/demo_robot_track.h"
#include "demo_files/map_io.h"
#include "partner_relations_test_support.h"
#include "recorded_partner/partner_links.h"
#include "recorded_partner/partner_relations.h"
#include "recorded_partner/run_lookup.h"
#include "test_demo_files.h"
#include "test_partner_run.h"
#include "tests.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <string>
#include <thread>
#include <vector>

// the partner's things, the runner's touches of them and their ties
// (docs/recorded_partner.md, "Ties"): each rule on recordings built here, then
// a report over every record pair.
namespace p2sr::tests {
	namespace {
		using recorded_partner::apart;
		using recorded_partner::grounded;
		using recorded_partner::link_kind_name;
		using recorded_partner::link_t;
		using recorded_partner::loiter_reach;
		using recorded_partner::moment_at;
		using recorded_partner::outcome_early;
		using recorded_partner::outcome_kind_name;
		using recorded_partner::outcome_kind_t;
		using recorded_partner::outcome_late;
		using recorded_partner::partner_outcome_t;
		using recorded_partner::runner_place;
		using recorded_partner::there_from;
		using recorded_partner::tie_holds;
		using recorded_partner::tie_state_t;

		// ---- a bridge's box from a demo ---------------------------------------------------

		// a wall's change in a packet: entering or changing its source and box,
		// or leaving the view.
		struct wall_packet_t {
			std::uint32_t m_server_tick;
			bool          m_enters;
			bool          m_leaves;
			std::uint32_t m_source;  // a handle; the invalid one from the projector itself
			vector_t      m_mins;
			vector_t      m_maxs;
		};

		constexpr std::int32_t wall_entity{ 5 };

		// the send tables: the world's and the projected wall's.
		void add_wall_tables( std::vector< std::uint8_t >& bytes ) {
			bit_writer_t tables;
			begin_send_table( tables, "DT_World", 1 );
			add_send_prop( tables, { sdk::DPT_Int, "m_nWorld", sdk::SPROP_UNSIGNED, 4 } );
			begin_send_table( tables, "DT_ProjectedWallEntity", 3 );
			add_send_prop( tables, { sdk::DPT_Int, "m_hSourcePortal", sdk::SPROP_UNSIGNED, sdk::NUM_NETWORKED_EHANDLE_BITS } );
			add_send_prop( tables, { sdk::DPT_Vector, "m_vWorldSpace_WallMins", sdk::SPROP_NOSCALE, 0 } );
			add_send_prop( tables, { sdk::DPT_Vector, "m_vWorldSpace_WallMaxs", sdk::SPROP_NOSCALE, 0 } );
			tables.put( 0, 1 );
			tables.put( 2, 16 );
			tables.put( 0, 16 );
			tables.put_string( "CWorld" );
			tables.put_string( "DT_World" );
			tables.put( 1, 16 );
			tables.put_string( "CProjectedWallEntity" );
			tables.put_string( "DT_ProjectedWallEntity" );
			add_frame( bytes, sdk::dem_datatables, 0 );
			add_int( bytes, static_cast< std::int32_t >( tables.m_bytes.size( ) ) );
			bytes.insert( bytes.end( ), tables.m_bytes.begin( ), tables.m_bytes.end( ) );
		}

		// one entity packet with the wall's state in it.
		void add_wall_packet( std::vector< std::uint8_t >& bytes, const wall_packet_t& packet ) {
			// the entity's number, and whether it comes or goes.
			bit_writer_t entity;
			entity.put( wall_entity, 6 );
			entity.put( packet.m_leaves ? 1u : 0u, 1 );
			entity.put( packet.m_enters ? 1u : 0u, 1 );  // of one that leaves: not deleted

			if( packet.m_enters ) {
				entity.put( 1, 2 );
				entity.put( 0, 10 );
			}

			// its source and its box.
			if( !packet.m_leaves ) {
				entity.put( 1, 1 );
				entity.put( 1, 1 );
				entity.put( packet.m_source, sdk::NUM_NETWORKED_EHANDLE_BITS );

				for( const vector_t& corner : { packet.m_mins, packet.m_maxs } ) {
					entity.put( 1, 1 );
					entity.put_float( corner.m_x );
					entity.put_float( corner.m_y );
					entity.put_float( corner.m_z );
				}

				entity.put( 0, 2 );
				entity.put( 127, 7 );
				entity.put( 127, 7 );
			}

			// the message around it.
			bit_writer_t body;
			body.put( sdk::net_Tick, sdk::NETMSG_TYPE_BITS );
			body.put( packet.m_server_tick, 32 );
			body.put( 0, 32 );
			body.put( sdk::svc_PacketEntities, sdk::NETMSG_TYPE_BITS );
			body.put( 0, sdk::MAX_EDICT_BITS );
			body.put( 0, 2 );
			body.put( 1, sdk::MAX_EDICT_BITS );
			body.put( static_cast< std::uint32_t >( entity.m_bits ), sdk::DELTASIZE_BITS );
			body.put( 0, 1 );
			body.append( entity );
			add_message_frame( bytes, sdk::dem_packet, static_cast< std::int32_t >( packet.m_server_tick ) - 1000, { }, body );
		}

		// a demo of one wall: a packet for each of its states.
		std::vector< std::uint8_t > wall_demo( const std::vector< wall_packet_t >& packets ) {
			std::vector< std::uint8_t > bytes = demo_bytes( "mp_coop_wall_intro", 200 );
			add_server_info( bytes, 0 );
			add_wall_tables( bytes );

			for( const wall_packet_t& packet : packets )
				add_wall_packet( bytes, packet );

			return bytes;
		}

		bool box_is( const demos::bridge_box_t& box, const demos::bridge_box_t& expected ) {
			return box.m_tick == expected.m_tick && box.m_until == expected.m_until &&
			       box.m_projected == expected.m_projected && box.m_source == expected.m_source &&
			       apart( box.m_mins, expected.m_mins ) == 0.0f && apart( box.m_maxs, expected.m_maxs ) == 0.0f;
		}

		// a bridge from its projector, then out of a portal, then the same again
		// (no new stretch), then turned upright, then out of view.
		bool test_bridge_boxes( ) {
			// the demo's wall at five ticks.
			const vector_t mins{ -32.0f, -500.0f, 172.0f }, maxs{ 32.0f, 500.0f, 172.0f }, up{ 32.0f, -480.0f, 672.0f };

			constexpr std::uint32_t           source{ 3u << 11 | 62u };  // a serial number over the index
			const std::vector< std::uint8_t > demo = wall_demo( {
			    { 1010, true, false, sdk::INVALID_NETWORKED_EHANDLE_VALUE, mins, maxs },
			    { 1020, false, false, source, mins, maxs },
			    { 1030, false, false, source, mins, maxs },
			    { 1040, false, false, source, mins, up },
			    { 1050, false, true, source, { }, {} },
			} );

			// read it back.
			std::vector< demos::carrier_use_t > uses;
			std::vector< demos::bridge_box_t >  boxes;
			const bool                          read = demos::read_carriers( demo.data( ), demo.size( ), uses, boxes );

			// one stretch for each place it was in.
			const bool passed = read && uses.empty( ) && boxes.size( ) == 3 &&
			                    box_is( boxes[ 0 ], { 1010, 1020, wall_entity, -1, mins, maxs } ) &&
			                    box_is( boxes[ 1 ], { 1020, 1040, wall_entity, 62, mins, maxs } ) &&
			                    box_is( boxes[ 2 ], { 1040, 1050, wall_entity, 62, mins, up } );
			if( !passed ) {
				std::printf( "    bridge boxes: read %d, %zu boxes\n", read, boxes.size( ) );

				for( const demos::bridge_box_t& box : boxes )
					std::printf( "      %d..%d entity %d source %d top %.0f\n", box.m_tick, box.m_until,
					             box.m_projected, box.m_source, box.m_maxs.m_z );
			}

			return passed;
		}

		// ---- hits ---------------------------------------------------------------------------

		// the runner jumps at 20 at 300 units a second and is stopped at 40, its
		// head at 172, or goes on.
		tie_run_t jump_run( const vector_t& from, bool stopped ) {
			tie_run_t run;
			run.partner( 80, { 600.0f, 0.0f, 0.0f } );
			run.runner( 20, from );
			run.runner( 40, { from.m_x, from.m_y, 100.0f } );
			run.runner( 60, { from.m_x, from.m_y, stopped ? 80.0f : 200.0f } );
			run.flies( run.m_runner, 21, 61 );
			run.pair( 12, -1 );
			run.bridge( 12, -1, 172.0f );

			return run;
		}

		bool test_hit_bridge( ) {
			// into the bridge from below.
			tie_run_t rising = jump_run( { }, true );
			rising.build( );
			const touch_t* bump = rising.touched( );

			const bool stopped = bump && bump->m_kind == thing_kind_t::bridge && bump->m_hit && bump->m_first >= 38 &&
			                     bump->m_first <= 40;

			// beside it, by 2 units.
			tie_run_t past = jump_run( { 50.0f, 0.0f, 0.0f }, false );
			past.build( );

			// walking under a bridge lower than its head.
			tie_run_t walking;
			walking.partner( 80, { 600.0f, 0.0f, 0.0f } );
			walking.runner( 0, { -300.0f, 0.0f, 0.0f } );
			walking.runner( 60, { 300.0f, 0.0f, 0.0f } );
			walking.runner( 80, { 300.0f, 0.0f, 0.0f } );
			walking.pair( 12, -1 );
			walking.bridge( 12, -1, 75.0f );
			walking.build( );

			// only the one into it is a touch.
			const bool passed = stopped && !past.touched( ) && !walking.touched( );
			if( !passed ) {
				rising.print( "rising" );
				past.print( "past" );
				walking.print( "walking" );
			}

			return passed;
		}

		bool test_hit_body( ) {
			// the partner stands at x 200; the runner flies at it at 480 units a
			// second, 20 up, and is stopped at 41.
			// the partner has one thing left to do in the first run only.
			tie_run_t flying;
			flying.partner( 80, { 200.0f, 0.0f, 0.0f } );
			flying.runner( 20, { 0.0f, 0.0f, 20.0f } );
			flying.runner( 41, { 168.0f, 0.0f, 20.0f } );
			flying.runner( 60, { 168.0f, 0.0f, 20.0f } );
			flying.flies( flying.m_runner, 21, 61 );
			tie_run_t way_out = flying;
			flying.m_demo.m_outcomes.push_back( outcome( 70, outcome_kind_t::use, "button", 9 ) );
			flying.build( );

			// the same with nothing left to do for either: a bump on the way out.
			way_out.build( );

			// only the run with something left to do was stopped by the partner.
			const touch_t* bump    = flying.touched( );
			const bool     stopped = bump && bump->m_kind == thing_kind_t::body && bump->m_hit && bump->m_first >= 40 &&
			                     bump->m_first <= 41;

			// the other way: away from the partner, as fast, then slower.
			tie_run_t leaving;
			leaving.partner( 80, { 200.0f, 0.0f, 0.0f } );
			leaving.runner( 38, { 168.0f, 0.0f, 20.0f } );
			leaving.runner( 39, { 160.0f, 0.0f, 20.0f } );
			leaving.runner( 60, { 160.0f, 0.0f, 20.0f } );
			leaving.flies( leaving.m_runner, 21, 61 );
			leaving.m_demo.m_outcomes = flying.m_demo.m_outcomes;
			leaving.build( );

			// side by side, a little more than two hulls apart.
			tie_run_t beside;
			beside.runner( 0, { 0.0f, 34.0f, 0.0f } );
			beside.runner( 80, { 240.0f, 34.0f, 0.0f } );
			beside.partner( 0, { } );
			beside.partner( 80, { 240.0f, 0.0f, 0.0f } );
			beside.m_demo.m_outcomes = flying.m_demo.m_outcomes;
			beside.build( );

			// none of the others is a touch.
			const bool passed = stopped && !way_out.touched( ) && !leaving.touched( ) && !beside.touched( );
			if( !passed ) {
				flying.print( "flying" );
				way_out.print( "way out" );
				leaving.print( "leaving" );
				beside.print( "side by side" );
			}

			return passed;
		}

		bool test_touch_portals( ) {
			// the runner takes the partner's portals.
			tie_run_t run = trip_run( 30, 106 );
			run.build( );
			const touch_t* one = run.touched( );

			// neither someone else's pair, nor one that isn't up yet.
			tie_run_t others = trip_run( 30, 106 );
			for( demos::gate_t& portal : others.m_demo.m_gates )
				portal.m_owner = runner_entity;

			others.build( );
			tie_run_t later = trip_run( 70, 106 );
			later.build( );

			// only the partner's pair, up by then, is a touch of its thing.
			const bool uses = run.m_demo.m_uses.size( ) == 1 && run.m_demo.m_uses[ 0 ].m_touch.m_first == 49 &&
			                  others.m_demo.m_uses.empty( );
			const bool passed = uses && run.touched( thing_kind_t::portals, false, 49, 49 ) && one->m_made == 24 &&
			                    one->m_end == 100 && one->m_gates[ 1 ].m_entity == exit_entity && !others.touched( ) &&
			                    !later.touched( );
			if( !passed ) {
				run.print( "portals" );
				others.print( "the runner's" );
				later.print( "not up" );
			}

			return passed;
		}

		// the runner's own pair is a thing of the partner's from its portal
		// placed over one of the two (at 106, shot at 100).
		void own_pair( tie_run_t& run, std::int32_t taken, const vector_t& over ) {
			for( demos::gate_t& portal : run.m_demo.m_gates )
				portal.m_owner = runner_entity;

			run.m_demo.m_gates.push_back(
			    gate( "orange portal 1", gate_kind_t::portal, taken, -1, over, partner_entity ) );
			run.m_demo.m_gates.back( ).m_portal = 1;
		}

		bool test_touch_own_portals( ) {
			// its own pair, then one of them taken over by the partner.
			tie_run_t run = trip_run( 30, 106 );
			own_pair( run, 106, exit_place );
			run.build( );

			// the runner keeps the pair until the partner's portal is over its own.
			const tie_t* keep = run.tie( tie_kind_t::keep );
			const bool   kept = keep && run.m_demo.m_ties.size( ) == 1 &&
			                  run.touched( thing_kind_t::portals, false, 49, 49 ) && keep->m_touch.m_made == -1 &&
			                  keep->m_end == 100 && keep->m_block == 99 && keep->m_uses == 1 &&
			                  keep->m_touch.m_gates[ 0 ].m_owner == runner_entity;

			// they may use it before the run's was up, but for one of theirs that was there before it.
			replay_demo_t      moved_back = run.m_demo;
			const std::int32_t sooner     = keep ? there_from( moved_back, keep->m_touch ) : -1;
			moved_back.m_gates.push_back(
			    gate( "blue portal 2", gate_kind_t::portal, 10, 20, exit_place, runner_entity ) );
			const bool early = kept && sooner == 0 && there_from( moved_back, keep->m_touch ) == 20;

			// placed beside it as the runner moves its own, and where it was
			// once it is gone.
			tie_run_t beside = trip_run( 30, 106 );
			own_pair( beside, 106, { exit_place.m_x + 80.0f, 0.0f, 0.0f } );
			beside.build( );
			tie_run_t gone = trip_run( 30, 106 );
			own_pair( gone, 107, exit_place );
			gone.build( );

			// the runner moves its exit at 80, the partner takes its entry at 106.
			tie_run_t moved = trip_run( 30, 80 );
			own_pair( moved, 106, entry_place );
			moved.m_demo.m_gates.front( ).m_close = 106;
			moved.build( );
			const tie_t* other = moved.tie( tie_kind_t::keep );
			const bool   later = other && other->m_end == 100 && other->m_block == 99;

			// its bridge out of its own pair.
			tie_run_t bridge;
			bridge.runner( 200, { 0.0f, 0.0f, 172.0f } );
			bridge.partner( 200, { 0.0f, 600.0f, 0.0f } );
			bridge.pair( 30, 106 );
			own_pair( bridge, 106, exit_place );
			bridge.carried( demos::carrier_kind_t::bridge, 40, 60 );
			bridge.build( );
			const tie_t* stood = bridge.tie( tie_kind_t::keep );
			const bool   rides = stood && bridge.touched( thing_kind_t::bridge, false, 40, 60 ) && stood->m_end == 100;

			// a portal beside the pair, or after it is gone, is no touch.
			const bool passed = kept && early && later && rides && !beside.touched( ) && !gone.touched( );
			if( !passed ) {
				run.print( "own pair" );
				beside.print( "beside" );
				gone.print( "gone before" );
				moved.print( "moved" );
				bridge.print( "own bridge" );
			}

			return passed;
		}

		// on its bridge, or in its funnel, from 40 to 60.
		bool carrier_touched( demos::carrier_kind_t kind, thing_kind_t thing ) {
			tie_run_t run;
			run.runner( 200, { 0.0f, 0.0f, 172.0f } );
			run.partner( 200, { 0.0f, 600.0f, 0.0f } );
			run.pair( 30, 106 );
			run.carried( kind, 40, 60 );

			// the same from the projector itself, which isn't the partner's thing.
			tie_run_t projectors                           = run;
			projectors.m_demo.m_carriers.front( ).m_source = -1;
			run.build( );
			projectors.build( );
			const touch_t* one = run.touched( );

			// only the one out of its portal is a touch.
			const bool passed = run.touched( thing, false, 40, 60 ) && one->m_made == 24 && one->m_end == 100 &&
			                    !projectors.touched( );
			if( !passed ) {
				run.print( "carrier" );
				projectors.print( "the projector's own" );
			}

			return passed;
		}

		bool test_touch_bridge( ) {
			// hops along it from 40, off its end at 60: one touch, until it is
			// no longer over it. then on the floor, and on it again: another.
			tie_run_t run;
			run.runner( 50, { 0.0f, 0.0f, 180.0f } );
			run.runner( 60, { 0.0f, 500.0f, 180.0f } );
			run.runner( 65, { 0.0f, 600.0f, 180.0f } );
			run.runner( 90, { 0.0f, 0.0f, 180.0f } );
			run.runner( 200, { 0.0f, 0.0f, 180.0f } );
			run.m_runner.m_grounds = { { 0, 0 }, { 40, 50 }, { 42, -1 }, { 52, 50 }, { 54, -1 }, { 70, 0 }, { 90, 50 }, { 95, 0 } };
			run.partner( 200, { 0.0f, 600.0f, 0.0f } );
			run.pair( 30, 106 );
			run.bridge( 30, 106, 172.0f );

			// three times carried: the first two are one touch.
			for( const std::int32_t from : { 40, 52, 90 } )
				run.carried( demos::carrier_kind_t::bridge, from, from == 90 ? 95 : from + 2 );

			run.build( );
			const std::vector< tie_t >& ties = run.m_demo.m_ties;

			const bool hops = ties.size( ) == 2 && ties[ 0 ].m_touch.m_first == 40 && ties[ 0 ].m_touch.m_last == 61 &&
			                  ties[ 1 ].m_touch.m_first == 90 && ties[ 1 ].m_touch.m_last == 95 &&
			                  ties[ 0 ].m_uses == 0;
			if( !hops )
				run.print( "hops" );

			return hops && carrier_touched( demos::carrier_kind_t::bridge, thing_kind_t::bridge );
		}

		bool test_touch_funnel( ) {
			return carrier_touched( demos::carrier_kind_t::funnel, thing_kind_t::funnel );
		}

		// the partner stands on the plate from 100 to 202, or beside it; the door that holds
		// open is at x 1000, where the runner passes.
		tie_run_t plate_run( float beside ) {
			tie_run_t run;
			run.runner( 0, { } );
			run.runner( 250, { 2000.0f, 0.0f, 0.0f } );
			run.partner( 300, { 0.0f, 600.0f - beside, 0.0f } );

			// the map's plate and door.
			add_entity( run.m_io, "prop_floor_button", "plate", { 0.0f, 600.0f, 0.0f },
			            { { "OnPressed", "door_a-*", "Open" } } );
			add_entity( run.m_io, "prop_dynamic", "door_a-door_lower", { 1000.0f, 0.0f, 0.0f } );

			// the door open while the plate is pressed.
			run.m_demo.m_gates.push_back( gate( "door_a", gate_kind_t::door, 110, 210, { 1000.0f, 0.0f, 0.0f } ) );
			run.m_demo.m_outcomes.push_back( outcome( 100, outcome_kind_t::press, "plate", 9 ) );
			run.m_demo.m_outcomes.push_back( outcome( 202, outcome_kind_t::release, "plate", 9 ) );
			run.m_demo.m_presses.push_back( press( 100, true, "plate" ) );
			run.m_demo.m_presses.push_back( press( 202, false, "plate" ) );

			for( partner_outcome_t& one : run.m_demo.m_outcomes )
				one.m_position = { 0.0f, 600.0f, 0.0f };

			return run;
		}

		// it holds a ball on the plate, and looks away from 150 on, with the ball there up to its end: it waits before
		// that, or standing still it would take the ball off.
		bool holds_on_plate( ) {
			tie_run_t run = plate_run( 60.0f );

			for( demos::track_moment_t& one : run.m_partner.m_moments )
				one.m_angles = one.m_tick < 150 ? vector_t{ 36.0f, 90.0f, 0.0f } : vector_t{ 36.0f, 180.0f, 0.0f };

			partner_held_t ball{ };
			ball.m_entity = ball_entity;
			ball.m_from   = 50;
			ball.m_to     = 230;

			for( std::int32_t tick = 51; tick < 230; ++tick )
				ball.m_path.push_back( { tick, { tick % 2 ? 3.0f : -3.0f, 600.0f, 20.0f }, { }, { }, 0u, 0u, tick } );

			run.m_demo.m_held.push_back( ball );
			run.build( );
			const tie_t* keep = run.tie( tie_kind_t::keep );

			if( keep && keep->m_block >= 145 && keep->m_block < 150 )
				return true;

			run.print( "ball on the plate" );
			return false;
		}

		bool test_touch_gate( ) {
			tie_run_t run = plate_run( 0.0f );
			run.build( );
			const touch_t* one = run.touched( );

			// the touch is where the runner passes through, made by the press.
			const bool passed = one && one->m_kind == thing_kind_t::gate && one->m_first > 100 && one->m_first < 125 &&
			                    one->m_last > 125 && one->m_last < 145 && one->m_made == 100 && one->m_end > one->m_last &&
			                    one->m_end <= 202;
			if( !passed )
				run.print( "gate" );

			return passed && holds_on_plate( );
		}

		// the partner lays a cube down at 90 that sends a laser to the catcher of the door at x 1000, open from 110, and
		// takes it up again at takes. the runner passes the door around 125.
		tie_run_t laser_run( const char* catcher, std::int32_t takes ) {
			tie_run_t run;
			run.runner( 0, { } );
			run.runner( 250, { 2000.0f, 0.0f, 0.0f } );
			run.partner( 300, { 0.0f, 600.0f, 0.0f } );

			add_entity( run.m_io, catcher, "", { 500.0f, 600.0f, 0.0f }, { { "OnPowered", "door_a", "Open" } } );
			add_entity( run.m_io, "prop_testchamber_door", "door_a", { 1000.0f, 0.0f, 0.0f } );
			run.m_demo.m_gates.push_back( gate( "door_a", gate_kind_t::door, 110, 210, { 1000.0f, 0.0f, 0.0f } ) );

			partner_held_t cube{ };
			cube.m_entity = ball_entity;
			cube.m_from   = 40;
			cube.m_to     = 90;
			run.m_demo.m_held.push_back( cube );
			cube.m_from = takes;
			cube.m_to   = 230;
			run.m_demo.m_held.push_back( cube );
			run.build( );

			return run;
		}

		// it leaves the cube there until the runner is through. not one it took before the door opened, nor one that does
		// nothing for it.
		bool test_tie_laid_in_laser( ) {
			const tie_run_t run   = laser_run( "prop_laser_catcher", 170 );
			const tie_run_t early = laser_run( "prop_laser_catcher", 105 );
			const tie_run_t other = laser_run( "logic_relay", 170 );
			const tie_t*    keep  = run.tie( tie_kind_t::keep );

			const bool stands = keep && keep->m_touch.m_kind == thing_kind_t::gate && keep->m_touch.m_made == 90 &&
			                    keep->m_block >= 160 && keep->m_block < 170;

			if( stands && early.m_demo.m_ties.empty( ) && other.m_demo.m_ties.empty( ) )
				return true;

			run.print( "a cube in the laser" );
			early.print( "one taken before" );
			other.print( "no laser" );
			return false;
		}

		// the partner jumps at 80 and uses a button at 106 that has the door open from 110, for a second by its button;
		// the demo has it closing at closes, -1 for not seen. the runner is there from 107 to 143.
		tie_run_t timed_door_run( const char* reset_input, std::int32_t closes, bool closes_itself = true ) {
			tie_run_t run;
			run.runner( 0, { } );
			run.runner( 250, { 2000.0f, 0.0f, 0.0f } );
			run.partner( 300, { 0.0f, 600.0f, 0.0f } );
			run.flies( run.m_partner, 81, 140 );

			add_entity( run.m_io, "prop_button", "timer", { 0.0f, 600.0f, 0.0f },
			            { { "OnPressed", "door_a", "Open" }, { "OnButtonReset", "door_a", reset_input } } );
			run.m_io.m_entities.back( ).m_values.push_back( { "Delay", "1" } );
			add_entity( run.m_io, "prop_testchamber_door", "door_a", { 1000.0f, 0.0f, 0.0f } );

			run.m_demo.m_gates.push_back( gate( "door_a", gate_kind_t::door, 110, closes, { 1000.0f, 0.0f, 0.0f } ) );
			run.m_demo.m_outcomes.push_back( outcome( 106, outcome_kind_t::use, "timer", 9 ) );

			if( !closes_itself )
				run.m_demo.m_outcomes.push_back( outcome( closes - 2, outcome_kind_t::use, "timer", 9 ) );

			run.m_demo.m_runner_moments = run.m_runner.m_moments;
			run.build( );

			return run;
		}

		// it stands before its jump until the runner is in time to go through, and no keep holds what ends by itself.
		bool test_tie_timed_gate( ) {
			const tie_run_t run   = timed_door_run( "Close", -1 );
			const tie_run_t stays = timed_door_run( "Skin", -1 );
			const tie_t*    ready = run.tie( tie_kind_t::ready );

			const bool stands = ready && run.m_demo.m_ties.size( ) == 1 && ready->m_block >= 79 && ready->m_block <= 80 &&
			                    ready->m_touch.m_timed && ready->m_touch.m_end == 170;

			if( !stands || !stays.m_demo.m_ties.empty( ) ) {
				run.print( "timed gate" );
				stays.print( "gate that stays open" );
				return false;
			}

			// one a second behind would find it closed, one ten ticks behind not.
			const tie_state_t  fresh{ };
			const std::int32_t block = ready->m_block;
			player_state_t     late{ };
			late.m_known    = true;
			late.m_velocity = { 480.0f, 0.0f, 0.0f };
			late.m_position = { 8.0f * static_cast< float >( block - 60 ), 0.0f, 0.0f };

			const bool waits = tie_holds( run.m_demo, *ready, late, block, 0, fresh );
			late.m_position  = { 8.0f * static_cast< float >( block - 10 ), 0.0f, 0.0f };
			const bool goes  = !tie_holds( run.m_demo, *ready, late, block, 0, fresh );

			if( !waits || !goes )
				std::printf( "    timed gate: waits %d goes %d\n", waits, goes );

			return waits && goes;
		}

		// the map's own logic closes it again (a Doors chamber's panel): as the run had it. one the partner closed isn't timed.
		bool test_tie_map_closes( ) {
			const tie_run_t run    = timed_door_run( "Skin", 170 );
			const tie_run_t closed = timed_door_run( "Skin", 170, false );
			const tie_t*    ready  = run.tie( tie_kind_t::ready );

			if( ready && ready->m_touch.m_timed && ready->m_touch.m_end == 170 && closed.m_demo.m_ties.empty( ) )
				return true;

			run.print( "gate the map closes" );
			closed.print( "gate the partner closes" );
			return false;
		}

		// the runner on the partner's head from 40 to 60; the partner came there
		// at 30 and walks off at 100.
		tie_run_t head_run( ) {
			tie_run_t run;
			run.partner( 20, { 300.0f, 0.0f, 0.0f } );
			run.partner( 34, { 0.0f, 0.0f, 0.0f } );
			run.partner( 100, { 0.0f, 0.0f, 0.0f } );
			run.partner( 200, { 400.0f, 0.0f, 0.0f } );
			run.runner( 200, { 0.0f, 0.0f, 72.0f } );
			run.m_runner.m_grounds.push_back( { 40, partner_entity } );
			run.m_runner.m_grounds.push_back( { 60, 0 } );

			return run;
		}

		bool test_touch_body( ) {
			// something left to do in the first run.
			tie_run_t run     = head_run( );
			tie_run_t way_out = run;
			run.m_demo.m_outcomes.push_back( outcome( 150, outcome_kind_t::use, "button", 9 ) );
			run.build( );

			// nothing left to do for either.
			way_out.build( );
			const touch_t* one = run.touched( );

			const bool passed = run.touched( thing_kind_t::body, false, 40, 60 ) && one->m_made > 30 && one->m_made <= 34 &&
			                    one->m_end > 100 && one->m_end < 110 && !way_out.touched( );
			if( !passed )
				run.print( "body" );

			return passed;
		}

		// both stand, the runner takes the ball out of the partner's hands.
		bool test_touch_object( ) {
			// the ball the partner held is the runner's touch of it.
			tie_run_t run;
			run.partner( 200, { } );
			run.runner( 200, { 100.0f, 0.0f, 0.0f } );
			run.ball( 30, 100, 101, 100 );
			run.build( );
			const touch_t* one = run.touched( );

			// one it never held.
			tie_run_t found;
			found.partner( 200, { } );
			found.runner( 200, { 100.0f, 0.0f, 0.0f } );
			found.ball( 30, 100, 101, 100 );
			found.m_demo.m_held.clear( );
			found.build( );

			const bool passed = run.touched( thing_kind_t::object, false, 100, 100 ) && one->m_entity == ball_entity &&
			                    one->m_made == 30 - outcome_early && !found.touched( );
			if( !passed ) {
				run.print( "object" );
				found.print( "not its" );
			}

			return passed;
		}

		// ---- the tie table ------------------------------------------------------------------------

		// the pair is gone at 106, shot away at 100.
		bool test_tie_keep( ) {
			tie_run_t run = trip_run( 30, 106 );
			run.build( );

			// once through it: kept until it is gone.
			const tie_t* once = run.tie( tie_kind_t::keep );
			const bool   kept = once && run.m_demo.m_ties.size( ) == 1 && once->m_touch.m_first == 49 &&
			                  once->m_block == 99 && once->m_end == 100 && once->m_uses == 1;

			// back through it at 80, and again at 150, when it isn't there: two uses.
			tie_run_t twice = trip_run( 30, 106 );
			twice.m_runner.m_moments.resize( 51 );
			twice.trip( twice.m_runner, { 2010.0f, 0.0f, 0.0f } );
			twice.runner( 80, { 2010.0f, 0.0f, 0.0f } );
			twice.trip( twice.m_runner, { 980.0f, 0.0f, 0.0f } );
			twice.runner( 150, { 980.0f, 0.0f, 0.0f } );
			twice.trip( twice.m_runner, { 2010.0f, 0.0f, 0.0f } );
			twice.runner( 200, { 2010.0f, 0.0f, 0.0f } );
			twice.build( );
			const tie_t* both = twice.tie( tie_kind_t::keep );

			const bool used = both && twice.m_demo.m_ties.size( ) == 1 && both->m_touch.m_first == 49 &&
			                  both->m_block == 99 && both->m_uses == 2;
			if( !( kept && used ) ) {
				run.print( "keep" );
				twice.print( "used twice" );
			}

			return kept && used;
		}

		// the partner in the air from 41 to 140: it can't stand between the trip
		// and the shot, so it stands before its jump.
		bool test_tie_no_ground( ) {
			tie_run_t run;
			run.runner( 0, { 800.0f, 0.0f, 0.0f } );
			run.runner( 49, { 980.0f, 0.0f, 0.0f } );
			run.trip( run.m_runner, { 2020.0f, 0.0f, 0.0f } );
			run.runner( 200, { 2200.0f, 0.0f, 0.0f } );
			run.partner( 40, { 0.0f, 600.0f, 0.0f } );
			run.partner( 90, { 0.0f, 600.0f, 200.0f } );
			run.partner( 140, { 0.0f, 600.0f, 0.0f } );
			run.partner( 200, { 0.0f, 600.0f, 0.0f } );
			run.flies( run.m_partner, 41, 140 );
			run.pair( 30, 106 );
			// kept for the run that never stands.
			tie_run_t never = run;

			// off at 61, and the runner back through at 80 and 84: one more tie, for both.
			tie_run_t back = run;
			back.m_runner.m_moments.resize( 51 );

			for( const std::int32_t tick : { 80, 84 } ) {
				back.runner( tick, { tick == 80 ? 2010.0f : 980.0f, 0.0f, 0.0f } );
				back.trip( back.m_runner, { tick == 80 ? 980.0f : 2010.0f, 0.0f, 0.0f } );
			}

			back.runner( 200, { 2010.0f, 0.0f, 0.0f } );
			back.m_partner.m_moments.clear( );
			back.partner( 60, { 0.0f, 600.0f, 0.0f } );
			back.partner( 100, { 0.0f, 600.0f, 200.0f } );
			back.partner( 140, { 0.0f, 600.0f, 0.0f } );
			back.partner( 200, { 0.0f, 600.0f, 0.0f } );
			back.m_partner.m_grounds = { { 0, 0 } };
			back.flies( back.m_partner, 61, 140 );
			back.build( );
			const std::vector< tie_t >& two = back.m_demo.m_ties;

			const bool again = two.size( ) == 2 && two[ 0 ].m_kind == tie_kind_t::keep && two[ 0 ].m_uses == 1 &&
			                   two[ 1 ].m_kind == tie_kind_t::ready && two[ 0 ].m_block == two[ 1 ].m_block &&
			                   two[ 1 ].m_touch.m_first == 80 && two[ 1 ].m_touch.m_last == 84;

			// it stands ready before its jump.
			run.build( );
			const tie_t* ready = run.tie( tie_kind_t::ready );
			const bool   jumps = ready && run.m_demo.m_ties.size( ) == 1 && ready->m_block >= 39 &&
			                   ready->m_block <= 40 && ready->m_end == 100 && ready->m_touch.m_first == 49;

			// in the air from the start: nowhere to stand.
			never.m_partner.m_grounds = { { 0, -1 }, { 140, 0 } };
			never.build( );

			const bool none = never.m_demo.m_ties.empty( ) && never.m_untied.size( ) == 1 &&
			                  never.touched( thing_kind_t::portals, false, 49, 49 );
			if( !( jumps && again && none ) ) {
				run.print( "no ground" );
				back.print( "twice" );
				never.print( "never" );
			}

			return jumps && again && none;
		}

		bool test_tie_sync( ) {
			tie_run_t run    = catch_run( );
			tie_run_t before = run;
			tie_run_t flown  = run;
			run.build( );

			// the catch is tied in step with the flight.
			const tie_t* sync = run.tie( tie_kind_t::sync );

			const bool tied = sync && run.m_demo.m_ties.size( ) == 1 && sync->m_takeoff == 30 && sync->m_block == 31 &&
			                  sync->m_end == 69 && sync->m_landing == 90;

			// placed before the runner took off, and never moved: nothing to wait for.
			before.m_demo.m_gates.back( ).m_open = 25;
			before.build( );
			const bool untied = before.m_demo.m_ties.empty( ) && before.m_untied.size( ) == 1;

			// shot by a partner in the air since 20: it stands before its jump.
			flown.flies( flown.m_partner, 20, 60 );
			flown.build( );
			const tie_t* ready = flown.tie( tie_kind_t::ready );

			const bool jumps = ready && flown.m_demo.m_ties.size( ) == 1 && ready->m_block == 19 &&
			                   ready->m_end == 44 && ready->m_touch.m_first == 69;
			if( !( tied && untied && jumps ) ) {
				run.print( "sync" );
				flown.print( "flown" );
				before.print( "made before" );
			}

			return tied && untied && jumps;
		}

		// where the flight of a sync begins for a runner off the ground since 10, who hangs still up to a tick, and whom no
		// packet shows between two others.
		std::int32_t flies_from( std::int32_t still, std::int32_t lost_from = -1, std::int32_t lost_to = -1 ) {
			tie_run_t run;
			run.partner( 200, { 0.0f, 600.0f, 0.0f } );
			run.runner( 0, { 850.0f, 0.0f, 0.0f } );
			run.runner( 20, { 850.0f, 0.0f, 50.0f } );
			run.runner( still, { 850.0f, 0.0f, 50.0f } );
			run.runner( 50, { 920.0f, 0.0f, 100.0f } );
			run.runner( 69, { 980.0f, 0.0f, 20.0f } );
			run.trip( run.m_runner, { 2020.0f, 0.0f, 20.0f } );
			run.runner( 90, { 2200.0f, 0.0f, 0.0f } );
			run.runner( 200, { 2200.0f, 0.0f, 0.0f } );
			run.flies( run.m_runner, 10, 90 );
			run.pair( 50, -1 );

			std::vector< demos::track_moment_t >& moments = run.m_runner.m_moments;
			const auto                            lost    = [ & ]( const demos::track_moment_t& one ) {
                return one.m_tick >= lost_from && one.m_tick <= lost_to;
			};
			moments.erase( std::remove_if( moments.begin( ), moments.end( ), lost ), moments.end( ) );

			run.build( );
			const tie_t* sync = run.tie( tie_kind_t::sync );

			return sync ? sync->m_takeoff : -1;
		}

		// in a funnel or a portal's hole they could still wait: they are off once they leave it, a tick before
		// the packet that shows it. a jump's top is no such place.
		bool test_tie_from_hanging( ) {
			const std::int32_t hangs = flies_from( 40 );
			const std::int32_t top   = flies_from( 24 );
			const std::int32_t lost  = flies_from( 24, 30, 48 );

			if( hangs != 39 || top != 9 || lost != 9 )
				std::printf( "    a sync's flight begins at %d for one who hangs, at %d for a jump, at %d for one out of sight\n",
				             hangs, top, lost );

			return hangs == 39 && top == 9 && lost == 9;
		}

		// the slack of the ready tie for a bridge at a height, which the partner makes in the air at 44 and the runner lands
		// on at 60. they come up past 200 until 40.
		std::int32_t bridge_slack( float height ) {
			tie_run_t run;
			run.partner( 200, { 0.0f, 600.0f, 0.0f } );
			run.runner( 20, { } );
			run.runner( 50, { 0.0f, 0.0f, 300.0f } );
			run.runner( 60, { 0.0f, 0.0f, height } );
			run.runner( 200, { 0.0f, 0.0f, height } );
			run.flies( run.m_runner, 21, 60 );
			run.flies( run.m_partner, 10, 80 );
			run.pair( 50, 160 );
			run.bridge( 50, 160, height );
			run.carried( demos::carrier_kind_t::bridge, 60, 100 );
			run.build( );
			const tie_t* ready = run.tie( tie_kind_t::ready );

			return ready ? ready->m_slack : -1;
		}

		// later than they were out of its place, they would have it over their head. a higher one is in nobody's way.
		bool test_tie_ready_bridge( ) {
			const std::int32_t through = bridge_slack( 200.0f );
			const std::int32_t over    = bridge_slack( 400.0f );

			if( through == 4 && over > 40 )
				return true;

			std::printf( "    tie ready bridge: slack %d through its place, %d under it\n", through, over );

			return false;
		}

		// the partner lets go at 100 (its press at 94), the ball rolls to 130.
		tie_run_t throw_run( std::int32_t taken, std::int32_t takeoff ) {
			tie_run_t run;
			run.partner( 200, { } );
			run.runner( takeoff, { 300.0f, 0.0f, 0.0f } );

			if( takeoff < 200 ) {
				run.runner( takeoff + 20, { 300.0f, 0.0f, 100.0f } );
				run.runner( takeoff + 40, { 300.0f, 0.0f, 0.0f } );
				run.runner( 200, { 300.0f, 0.0f, 0.0f } );
				run.flies( run.m_runner, takeoff + 1, takeoff + 40 );
			}

			run.ball( 30, 100, 130, taken );
			run.build( );

			return run;
		}

		// the partner's button at 60 drops a cube at 80 that the runner takes at a tick.
		tie_run_t drop_run( std::int32_t rest, std::int32_t taken ) {
			tie_run_t run;
			run.partner( 200, { } );
			run.runner( 200, { 300.0f, 0.0f, 0.0f } );
			run.ball( 30, 100, rest, taken );
			run.m_demo.m_held.clear( );
			run.m_demo.m_drops.clear( );

			recorded_partner::partner_outcome_t press{ };
			press.m_tick = 60;
			press.m_kind = recorded_partner::outcome_kind_t::press;
			run.m_demo.m_outcomes.push_back( press );

			recorded_partner::partner_fall_t fall{ };
			fall.m_entity = ball_entity;
			fall.m_path.resize( 2 );
			fall.m_path.front( ).m_tick = 80;
			fall.m_path.back( ).m_tick  = rest;
			run.m_demo.m_falls.push_back( fall );
			run.build( );

			return run;
		}

		// what they catch out of a dropper it drops once they are in place, what lay there first at any time.
		bool test_tie_dropped( ) {
			const tie_run_t caught = drop_run( 110, 112 );
			const tie_run_t lies   = drop_run( 110, 160 );
			const tie_t*    ready  = caught.tie( tie_kind_t::ready );
			const bool      waits  = ready && caught.m_demo.m_ties.size( ) == 1 && ready->m_block == 59 &&
			                   ready->m_touch.m_first == 112 && ready->m_slack == 1;

			if( !waits || !lies.m_demo.m_ties.empty( ) ) {
				caught.print( "caught" );
				lies.print( "lies there" );
			}

			return waits && lies.m_demo.m_ties.empty( ) && lies.m_demo.m_uses.size( ) == 1;
		}

		bool test_tie_ready( ) {
			// taken off the ground by a standing runner: ready for the throw.
			const tie_run_t standing = throw_run( 120, 200 );
			const tie_t*    ready    = standing.tie( tie_kind_t::ready );
			const bool      thrown   = ready && standing.m_demo.m_ties.size( ) == 1 && ready->m_end == 94 &&
			                    ready->m_block == 93 && ready->m_touch.m_first == 120;

			// caught in the air, thrown during the jump: in step with it.
			const tie_run_t flying = throw_run( 110, 85 );
			const tie_t*    sync   = flying.tie( tie_kind_t::sync );
			const bool      caught = sync && flying.m_demo.m_ties.size( ) == 1 && sync->m_takeoff == 85 &&
			                    sync->m_block == 86 && sync->m_end == 110;

			// at rest for a while: anyone's.
			const tie_run_t resting = throw_run( 160, 200 );
			const bool      free    = resting.m_demo.m_ties.empty( ) && !resting.touched( );
			if( !( thrown && caught && free ) ) {
				standing.print( "thrown" );
				flying.print( "caught" );
				resting.print( "at rest" );
			}

			return thrown && caught && free;
		}

		// ---- the report over the record pairs -------------------------------------------

		// a stretch this long, in ticks, within loiter_reach is a wait; what the
		// runner did this long before its end ended it.
		constexpr std::int32_t wait_ticks{ 30 };

		// one side of a board run: its partner's demo and both robots' tracks.
		struct side_t {
			replay_demo_t           m_demo;
			demos::robot_track_t    m_runner;
			demos::robot_track_t    m_partner;
			std::vector< untied_t > m_untied;
			bool                    m_read{ };
		};

		// what the whole report counts, by name.
		using counts_t = std::map< std::string, int >;

		// what the runner did in (from, to], by its own demo's outcomes and its track.
		std::string acts( const side_t& side, const replay_demo_t& runner, std::int32_t from, std::int32_t to ) {
			std::vector< std::pair< std::int32_t, std::string > > found;

			const auto in = [ & ]( std::int32_t tick ) { return tick > from && tick <= to; };

			// its presses and shots.
			for( const partner_outcome_t& outcome : runner.m_outcomes ) {
				if( in( outcome.m_tick ) )
					found.push_back( { outcome.m_tick, outcome_kind_name( outcome.m_kind ) } );
			}

			// its takeoffs and landings.
			const std::vector< demos::track_ground_t >& grounds = side.m_runner.m_grounds;
			for( std::size_t index = 1; index < grounds.size( ); ++index ) {
				if( in( grounds[ index ].m_tick ) &&
				    ( grounds[ index ].m_entity < 0 ) != ( grounds[ index - 1 ].m_entity < 0 ) )
					found.push_back(
					    { grounds[ index ].m_tick, grounds[ index ].m_entity < 0 ? "took off" : "landed" } );
			}

			// its trips through portals.
			const std::vector< demos::track_moment_t >& moments = side.m_runner.m_moments;
			for( std::size_t index = 1; index < moments.size( ); ++index ) {
				if( in( moments[ index ].m_tick ) && trip( moments[ index - 1 ].m_tick, moments[ index - 1 ].m_position,
				                                           moments[ index ].m_tick, moments[ index ].m_position ) )
					found.push_back( { moments[ index ].m_tick, "trip" } );
			}

			// all in the order they happened.
			std::stable_sort( found.begin( ), found.end( ),
			                  []( const auto& left, const auto& right ) { return left.first < right.first; } );
			std::string out;

			for( const auto& one : found )
				print( out, "%s%s %d", out.empty( ) ? "" : ", ", one.second.c_str( ), one.first );

			return out.empty( ) ? "nothing" : out;
		}

		// the partner's waits that no tie explains.
		void waits( const side_t& side, const replay_demo_t& runner, std::string& out, counts_t& counts ) {
			const replay_demo_t&                       demo    = side.m_demo;
			const std::vector< demos::demo_moment_t >& moments = demo.m_moments;
			for( std::size_t from = 0; from < moments.size( ); ) {
				// a wait starts on the ground, after the run does.
				if( moments[ from ].m_tick <= demo.m_run_start || !grounded( demo, from ) ) {
					++from;
					continue;
				}

				// as far as it stays near there.
				std::size_t until = from;
				while( until + 1 < moments.size( ) && grounded( demo, until + 1 ) &&
				       apart( moments[ until + 1 ].m_position, moments[ from ].m_position ) <= loiter_reach )
					++until;

				const std::int32_t first = moments[ from ].m_tick, last = moments[ until ].m_tick;
				if( last - first < wait_ticks ) {
					++from;
					continue;
				}

				// a tie that covers it explains it.
				from            = until + 1;
				const bool tied = std::any_of( demo.m_ties.begin( ), demo.m_ties.end( ), [ & ]( const tie_t& tie ) {
					return tie.m_kind == tie_kind_t::sync ? tie.m_block <= last && tie.m_end >= first
					                                      : tie.m_block >= first && tie.m_block <= last;
				} );

				if( tied )
					continue;

				// its own need: a link of its that stands there, or whose thing the
				// runner made in the meantime.
				std::string need;

				for( const link_t& link : demo.m_links ) {
					const bool here = link.m_block >= first && link.m_block <= last,
					           made = link.m_made > first &&
					                  link.m_made <= last + outcome_late;
					if( ( here || made ) && need.empty( ) )
						need = link_kind_name( link.m_kind );
				}

				const std::string did = until + 1 == moments.size( ) ? "the run's end"
				                                                     : acts( side, runner, last - wait_ticks, last );
				++counts[ need.empty( ) ? "wait unexplained" : "wait for its own need, " + need ];
				print( out, "      wait %d..%d, %s: the runner: %s\n", first, last,
				       need.empty( ) ? "unexplained" : ( "its own need (" + need + ")" ).c_str( ), did.c_str( ) );
			}
		}

		void report( const char* name, const side_t& side, const replay_demo_t& runner, std::string& out,
		             counts_t& counts ) {
			const replay_demo_t& demo = side.m_demo;
			print( out, "    %s, partner %s (%s, run start %d)\n", name,
			       demo.m_robot == robot_t::blue ? "blue" : "orange", demo.m_map, demo.m_run_start );

			// each tie.
			for( const tie_t& tie : demo.m_ties ) {
				++counts[ std::string( "tie " ) + tie_kind_name( tie.m_kind ) + " " +
				          thing_kind_name( tie.m_touch.m_kind ) + ( tie.m_touch.m_hit ? " hit" : "" ) ];
				print( out, "      %s %s: b %d end %d", tie_kind_name( tie.m_kind ), describe( tie.m_touch ).c_str( ),
				       tie.m_block, tie.m_end );

				if( tie.m_kind == tie_kind_t::sync )
					print( out, " a_R %d", tie.m_takeoff );
				else if( tie.m_kind == tie_kind_t::keep )
					print( out, " uses %d", tie.m_uses );

				out += '\n';
			}

			// each use, with where the runner was before it, at it and after it.
			for( const use_t& use : demo.m_uses ) {
				print( out, "      use %s: from %d", describe( use.m_touch ).c_str( ), use.m_from );

				for( const std::int32_t tick : { use.m_from, use.m_touch.m_first, use.m_landing } ) {
					const demos::track_moment_t* at = moment_at( demo.m_runner_moments, tick );

					if( at )
						print( out, ", %d (%.0f %.0f %.0f)", tick, static_cast< double >( at->m_position.m_x ),
						       static_cast< double >( at->m_position.m_y ), static_cast< double >( at->m_position.m_z ) );
				}

				out += '\n';
			}

			// each touch without one.
			for( const untied_t& one : side.m_untied ) {
				++counts[ std::string( "no tie " ) + thing_kind_name( one.m_touch.m_kind ) +
				          ( one.m_touch.m_hit ? " hit" : "" ) + ": " + one.m_why ];
				print( out, "      no tie: %s: %s\n", describe( one.m_touch ).c_str( ), one.m_why );
			}

			waits( side, runner, out, counts );
		}

		// whether the partner is off the ground at a tick it is stood at, and say so.
		bool in_air( const char* name, const replay_demo_t& demo, std::int32_t block, const char* what,
		             std::string& out ) {
			if( block < 0 || demo.m_on_ground[ static_cast< std::size_t >( block ) ] )
				return false;

			print( out, "    %s, partner %s: its %s stands it in the air at %d\n", name,
			       demo.m_robot == robot_t::blue ? "blue" : "orange", what, block );

			return true;
		}

		// a link or tie would stand the partner in the air.
		bool stands_in_air( const char* name, const replay_demo_t& demo, std::string& out ) {
			bool       found{ };
			const auto look = [ & ]( std::int32_t block, const char* what ) {
				found |= in_air( name, demo, block, what, out );
			};

			for( const link_t& link : demo.m_links )
				look( link.m_block, link_kind_name( link.m_kind ) );

			for( const tie_t& tie : demo.m_ties )
				look( tie.m_block, tie_kind_name( tie.m_kind ) );

			return found;
		}

		// where the two push along each other, one on the run's pace isn't waited for.
		bool holds_up( const char* name, const replay_demo_t& demo, std::string& out ) {
			bool found{ };

			for( const tie_t& tie : demo.m_ties ) {
				player_state_t runner{ };
				runner.m_known    = true;
				runner.m_grounded = true;
				runner.m_velocity = { 175.0f, 0.0f, 0.0f };

				// the newest command the server ran can be that of the tick before.
				for( const std::int32_t behind : { 0, 1 } ) {
					if( tie.m_kind != tie_kind_t::beside ||
					    !runner_place( demo.m_runner_moments, tie.m_block + 1 - behind, runner.m_position ) ||
					    !tie_holds( demo, tie, runner, tie.m_block, behind, { } ) )
						continue;

					print( out, "    %s: the partner waits at %d for one on the run's pace, %d behind\n", name, tie.m_block,
					       behind );
					found = true;
				}
			}

			return found;
		}

		struct record_pair_t {
			const char* m_name;
			const char* m_blue;
			const char* m_orange;
		};

		// what the record pairs' workers share: each pair's text, counts and verdict.
		struct record_run_t {
			const record_pair_t*        m_pairs;
			std::size_t                 m_pair_count;
			std::vector< std::string >  m_texts;
			std::vector< counts_t >     m_counts;
			std::vector< std::uint8_t > m_good;
			std::atomic_size_t          m_next{ };
		};

		// one worker: takes the next pair until none is left.
		void check_record_pairs( record_run_t& run ) {
			for( std::size_t at = run.m_next++; at < run.m_pair_count; at = run.m_next++ ) {
				const record_pair_t& pair = run.m_pairs[ at ];
				side_t               sides[ 2 ];

				for( std::size_t side = 0; side < 2; ++side ) {
					demos::map_io_t io;
					side_t&         one = sides[ side ];
					one.m_read          = board_links( side == 0 ? pair.m_blue : pair.m_orange,
                                              side == 0 ? pair.m_orange : pair.m_blue, one.m_demo, one.m_runner,
					                          one.m_partner, io );
					build_relations( one.m_demo, &io, one.m_runner, one.m_partner, &one.m_untied );
				}

				// both demos are of one run, so it starts once.
				run.m_good[ at ] = !sides[ 0 ].m_read || !sides[ 1 ].m_read ||
				                   sides[ 0 ].m_demo.m_run_start == sides[ 1 ].m_demo.m_run_start;

				if( !run.m_good[ at ] )
					print( run.m_texts[ at ], "    %s: its two sides start at %d and %d\n", pair.m_name,
					       sides[ 0 ].m_demo.m_run_start, sides[ 1 ].m_demo.m_run_start );

				for( std::size_t side = 0; side < 2; ++side ) {
					if( !sides[ side ].m_read ) {
						print( run.m_texts[ at ], "    %s: a demo or the map is missing\n", pair.m_name );
						continue;
					}

					report( pair.m_name, sides[ side ], sides[ 1 - side ].m_demo, run.m_texts[ at ],
					        run.m_counts[ at ] );
					++run.m_counts[ at ][ "sides read" ];

					if( stands_in_air( pair.m_name, sides[ side ].m_demo, run.m_texts[ at ] ) ||
					    holds_up( pair.m_name, sides[ side ].m_demo, run.m_texts[ at ] ) )
						run.m_good[ at ] = false;

					for( const tie_t& tie : sides[ side ].m_demo.m_ties ) {
						const bool inside = tie.m_touch.m_first <= tie.m_block && tie.m_block < tie.m_end;
						const bool right  = tie.m_kind == tie_kind_t::keep ? inside : tie.m_block <= tie.m_end;
						run.m_good[ at ]  = run.m_good[ at ] && right;
					}
				}
			}
		}

		// every record pair (tests/game/partner_full_runs.ps1), both sides:
		// reports only, but fails when a pair's sides start apart, a tie breaks its rule's own order, something stands the
		// partner in the air, or it waits for a wallstrafe of one who is on time.
		bool test_record_pairs( ) {
			static constexpr record_pair_t pairs[]{
			    { "Doors", "184545", "184544" },
			    { "Buttons", "111781", "111780" },
			    { "Lasers", "67590", "67591" },
			    { "Rat Maze", "185505", "185504" },
			    { "Laser Crusher", "156180", "156179" },
			    { "Behind the Scenes", "84064", "84065" },
			    { "Flings", "131849", "131850" },
			    { "Infinifling", "160256", "160257" },
			    { "Team Retrieval", "126674", "126673" },
			    { "Vertical Flings", "95163", "95164" },
			    { "Catapults", "174733", "174734" },
			    { "Multifling", "139389", "139388" },
			    { "Fling Crushers", "124195", "124194" },
			    { "Industrial Fan", "159484", "159483" },
			    { "Cooperative Bridges", "158705", "158704" },
			    { "Bridge Swap", "58948", "58947" },
			    { "Fling Block", "144537", "144538" },
			    { "Catapult Block", "111166", "111165" },
			    { "Bridge Fling", "84830", "84831" },
			    { "Turret Walls", "106471", "106472" },
			    { "Turret Assassin", "111201", "111200" },
			    { "Bridge Testing", "129454", "129453" },
			    { "Cooperative Funnels", "158095", "158096" },
			    { "Funnel Drill", "109592", "109591" },
			    { "Funnel Catch", "143921", "143923" },
			    { "Funnel Laser", "111799", "111800" },
			    { "Cooperative Polarity", "85113", "85112" },
			    { "Funnel Hop", "145642", "145643" },
			    { "Advanced Polarity", "160008", "160009" },
			    { "Funnel Maze", "158499", "158500" },
			    { "Turret Warehouse", "184368", "184367" },
			    { "Repulsion Jumps", "127362", "127363" },
			    { "Double Bounce", "109520", "109519" },
			    { "Bridge Repulsion", "63892", "63893" },
			    { "Wall Repulsion", "85066", "85067" },
			    { "Propulsion Crushers", "144628", "144627" },
			    { "Turret Ninja", "97171", "97172" },
			    { "Propulsion Retrieval", "151101", "151102" },
			    { "Vault Entrance", "175094", "175095" },
			    { "Separation", "144261", "144260" },
			    { "Triple Axis", "96211", "96212" },
			    { "Catapult Catch", "56453", "56452" },
			    { "Bridge Gels", "139238", "139239" },
			    { "Maintenance", "171525", "171526" },
			    { "Bridge Catch", "89245", "89246" },
			    { "Double Lift", "187335", "187336" },
			    { "Gel Maze", "183767", "183768" },
			    { "Crazier Box", "145511", "145512" },
			};

			constexpr std::size_t count = std::size( pairs );

			if( os::environment_variable( "P2SR_TEST_DEMOS" ).empty( ) ||
			    os::environment_variable( "P2SR_TEST_GAME" ).empty( ) ) {
				std::printf( "    record pair relations: skipped (no P2SR_TEST_DEMOS demos or P2SR_TEST_GAME)\n" );
				return true;
			}

			record_run_t run{ pairs, count, std::vector< std::string >( count ), std::vector< counts_t >( count ),
			                  std::vector< std::uint8_t >( count ) };

			// eight workers go through the pairs.
			std::vector< std::thread > workers;

			for( int index = 0; index < 8; ++index )
				workers.emplace_back( check_record_pairs, std::ref( run ) );

			for( std::thread& worker : workers )
				worker.join( );

			// each pair's text in order, then the counts of them all.
			counts_t total;

			for( std::size_t at = 0; at < count; ++at ) {
				std::fputs( run.m_texts[ at ].c_str( ), stdout );

				for( const auto& one : run.m_counts[ at ] )
					total[ one.first ] += one.second;
			}

			for( const auto& one : total )
				std::printf( "    %4d %s\n", one.second, one.first.c_str( ) );

			return std::all_of( run.m_good.begin( ), run.m_good.end( ), []( std::uint8_t one ) { return one != 0; } );
		}

		constexpr test_t tests[]{
		    { "partner relations bridge boxes", test_bridge_boxes },
		    { "partner relations hit bridge", test_hit_bridge },
		    { "partner relations hit body", test_hit_body },
		    { "partner relations touch portals", test_touch_portals },
		    { "partner relations touch own portals", test_touch_own_portals },
		    { "partner relations touch bridge", test_touch_bridge },
		    { "partner relations touch funnel", test_touch_funnel },
		    { "partner relations touch gate", test_touch_gate },
		    { "partner relations tie timed gate", test_tie_timed_gate },
		    { "partner relations tie laid in a laser", test_tie_laid_in_laser },
		    { "partner relations tie map closes", test_tie_map_closes },
		    { "partner relations touch body", test_touch_body },
		    { "partner relations touch object", test_touch_object },
		    { "partner relations tie keep", test_tie_keep },
		    { "partner relations tie no ground", test_tie_no_ground },
		    { "partner relations tie sync", test_tie_sync },
		    { "partner relations tie from hanging", test_tie_from_hanging },
		    { "partner relations tie dropped", test_tie_dropped },
		    { "partner relations tie ready", test_tie_ready },
		    { "partner relations tie ready bridge", test_tie_ready_bridge },
		    { "partner relations record pairs", test_record_pairs },
		};
	}

	// partner relation tests go here, in this file only.
	const add_tests_t add{ tests };
}
