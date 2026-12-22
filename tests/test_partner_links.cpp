#include "demos/demo_robot_track.h"
#include "demos/demos.h"
#include "files.h"
#include "meetings/meetings.h"
#include "recorded_partner/partner_links.h"
#include "recorded_partner/replay.h"
#include "test_partner_run.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "user_data.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

// a partner track's links (#1496, docs/recorded-partner-plan.md, "Links"):
// each kind's rule on demos built here, then the world record demos.
namespace p2sr::tests {
	namespace {
		using namespace recorded_partner;
		using demos::gate_kind_t;
		using demos::gate_t;

		// ---- building a run ---------------------------------------------------------

		// orange plays the partner (its portals are player 2's), blue the runner.
		replay_demo_t partner_demo( ) {
			replay_demo_t demo;
			demo.m_robot     = robot_t::orange;
			demo.m_run_start = 0;
			return demo;
		}

		demos::robot_track_t runner_track( ) {
			demos::robot_track_t track;
			track.m_robot = robot_t::blue;
			return track;
		}

		// one moment a tick from first to last, from one place to another.
		void walk( replay_demo_t& demo, std::int32_t first, std::int32_t last, const vector_t& from, const vector_t& to ) {
			for( std::int32_t tick = first; tick <= last; ++tick ) {
				const float    part = last > first ? static_cast< float >( tick - first ) / static_cast< float >( last - first ) : 0.0f;
				const vector_t at{ from.m_x + ( to.m_x - from.m_x ) * part, from.m_y + ( to.m_y - from.m_y ) * part, from.m_z + ( to.m_z - from.m_z ) * part };
				demo.m_moments.push_back( { tick, at, { }, { }, 0u, 0u, tick } );
			}
		}

		void walk( demos::robot_track_t& track, std::int32_t first, std::int32_t last, const vector_t& from, const vector_t& to ) {
			for( std::int32_t tick = first; tick <= last; ++tick ) {
				const float part = last > first ? static_cast< float >( tick - first ) / static_cast< float >( last - first ) : 0.0f;
				track.m_moments.push_back( { tick, { from.m_x + ( to.m_x - from.m_x ) * part, from.m_y + ( to.m_y - from.m_y ) * part, from.m_z + ( to.m_z - from.m_z ) * part }, { }, false } );
			}
		}

		std::size_t count( const replay_demo_t& demo, link_kind_t kind, link_side_t side ) {
			return static_cast< std::size_t >( std::count_if( demo.m_links.begin( ), demo.m_links.end( ), [ & ]( const link_t& link ) {
				return link.m_kind == kind && link.m_side == side;
			} ) );
		}

		const link_t* find_link( const replay_demo_t& demo, link_kind_t kind, link_side_t side ) {
			for( const link_t& link : demo.m_links ) {
				if( link.m_kind == kind && link.m_side == side )
					return &link;
			}
			return nullptr;
		}

		void print_links( const char* what, const replay_demo_t& demo ) {
			std::printf( "    %s (%s, run start %d):\n", what, demo.m_map, demo.m_run_start );
			for( const link_t& link : demo.m_links ) {
				std::printf( "      %s %s p %d c/k %d e %d b %d loiter %d lag %d", link_kind_name( link.m_kind ), link_side_name( link.m_side ), link.m_made, link.m_used, link.m_end,
				             link.m_block, link.m_loiter, link.m_lag );
				if( link.m_kind == link_kind_t::portal && link.m_side == link_side_t::hold )
					std::printf( " uses %d", link.m_uses );
				if( link.m_kind == link_kind_t::portal || link.m_kind == link_kind_t::carrier )
					std::printf( " %s (%d) -> %s (%d)", link.m_gates[ 0 ].m_name, link.m_gates[ 0 ].m_open, link.m_gates[ 1 ].m_name, link.m_gates[ 1 ].m_open );
				else if( link.m_kind == link_kind_t::gate )
					std::printf( " %s %s", demos::gate_kind_name( link.m_gates[ 0 ].m_kind ), link.m_gates[ 0 ].m_name );
				else if( link.m_kind == link_kind_t::join && link.m_meeting >= 0 )
					std::printf( " %s", demo.m_meetings[ static_cast< std::size_t >( link.m_meeting ) ].m_name );
				else if( link.m_kind == link_kind_t::press )
					std::printf( " %s", link.m_target );
				std::printf( "\n" );
			}
		}

		// ---- the rules ------------------------------------------------------------------

		bool test_grounded( ) {
			replay_demo_t standing = partner_demo( );
			walk( standing, 0, 10, { }, { 100.0f, 0.0f, 0.0f } );
			// a bunny hop: falling, then rising again between two moments.
			replay_demo_t hop = partner_demo( );
			for( const float z : { 40.0f, 20.0f, 8.0f, 12.0f, 40.0f } )
				hop.m_moments.push_back( { static_cast< std::int32_t >( hop.m_moments.size( ) ), { 0.0f, 0.0f, z }, { }, { }, 0u, 0u, 0 } );
			replay_demo_t air = partner_demo( );
			for( const float z : { 0.0f, 50.0f, 90.0f, 120.0f } )
				air.m_moments.push_back( { static_cast< std::int32_t >( air.m_moments.size( ) ), { 0.0f, 0.0f, z }, { }, { }, 0u, 0u, 0 } );

			const bool stands = grounded( standing.m_moments, 5 );
			const bool lands  = grounded( hop.m_moments, 3 ) && !grounded( hop.m_moments, 2 );
			const bool flies  = !grounded( air.m_moments, 2 );
			if( !( stands && lands && flies ) )
				std::printf( "    grounded: stands %d lands %d flies %d\n", stands, lands, flies );
			return stands && lands && flies;
		}

		// stands from 0 to 147 (148 already rises), jumps from 149 to 170,
		// stands again after.
		replay_demo_t jumping_demo( ) {
			replay_demo_t demo = partner_demo( );
			walk( demo, 0, 148, { }, { 148.0f, 0.0f, 0.0f } );
			for( std::int32_t tick = 149; tick <= 170; ++tick ) {
				const float up = static_cast< float >( ( tick - 148 ) * ( 171 - tick ) );
				demo.m_moments.push_back( { tick, { static_cast< float >( tick ), 0.0f, up }, { }, { }, 0u, 0u, tick } );
			}
			walk( demo, 171, 200, { 171.0f, 0.0f, 0.0f }, { 200.0f, 0.0f, 0.0f } );
			return demo;
		}

		bool test_block_tick( ) {
			replay_demo_t demo = jumping_demo( );
			demo.m_outcomes.push_back( outcome( 120, outcome_kind_t::portal, "orange portal 1" ) );
			const std::int32_t before_jump = block_tick( demo, 160 );
			demo.m_outcomes.push_back( outcome( 146, outcome_kind_t::portal, "orange portal 2" ) );
			const std::int32_t after_outcome = block_tick( demo, 160 );
			demo.m_outcomes.push_back( outcome( 147, outcome_kind_t::portal, "orange portal 1" ) );
			const std::int32_t committed = block_tick( demo, 160 );

			const bool ok = before_jump == 147 && after_outcome == 147 && committed == -1;
			if( !ok )
				std::printf( "    block tick: %d %d %d\n", before_jump, after_outcome, committed );
			return ok;
		}

		bool test_portal_links( ) {
			const vector_t entry{ 0.0f, 0.0f, 0.0f }, exit{ 2000.0f, 0.0f, 0.0f };

			// the partner through the runner's pair: one link, p the later placement.
			replay_demo_t wait = partner_demo( );
			wait.m_gates.push_back( gate( "blue portal 1", gate_kind_t::portal, 100, -1, entry, 1 ) );
			wait.m_gates.push_back( gate( "blue portal 2", gate_kind_t::portal, 120, -1, exit, 1 ) );
			walk( wait, 1, 130, { -200.0f, 0.0f, 0.0f }, entry );
			walk( wait, 131, 140, exit, { 2100.0f, 0.0f, 0.0f } );
			build_links( wait, nullptr, nullptr, nullptr );
			const link_t* used  = find_link( wait, link_kind_t::portal, link_side_t::wait );
			const bool    waits = count( wait, link_kind_t::portal, link_side_t::wait ) == 1 && used && used->m_made == 120 && used->m_used == 130 &&
			                   std::strcmp( used->m_gates[ 0 ].m_name, "blue portal 1" ) == 0 && std::strcmp( used->m_gates[ 1 ].m_name, "blue portal 2" ) == 0 &&
			                   used->m_block == 129 && used->m_lag == 0;

			// back through the pair in the air after the first trip: the
			// second wait's block is after that trip, so committed here.
			replay_demo_t twice = wait;
			twice.m_moments.clear( );
			walk( twice, 1, 130, { -200.0f, 0.0f, 0.0f }, entry );
			walk( twice, 131, 140, exit, { 2000.0f, 0.0f, 100.0f } );
			walk( twice, 141, 150, entry, { 0.0f, 0.0f, 900.0f } );
			build_links( twice, nullptr, nullptr, nullptr );
			const bool after_trip = count( twice, link_kind_t::portal, link_side_t::wait ) == 2 && twice.m_links.back( ).m_used == 140 &&
			                        twice.m_links.back( ).m_block == -1;

			// in the air from 101, before the pair stood (120): committed
			// (#1516). a pair up within a packet step of its take-off waits.
			replay_demo_t trusted = wait;
			trusted.m_moments.clear( );
			walk( trusted, 1, 100, { -200.0f, 0.0f, -1000.0f }, { -200.0f, 0.0f, -1000.0f } );
			walk( trusted, 101, 130, { -200.0f, 0.0f, -1000.0f }, entry );
			walk( trusted, 131, 140, exit, { 2100.0f, 0.0f, 0.0f } );
			build_links( trusted, nullptr, nullptr, nullptr );
			const bool blind            = trusted.m_links.size( ) == 1 && trusted.m_links[ 0 ].m_made == 120 && trusted.m_links[ 0 ].m_block == -1;
			trusted.m_gates[ 1 ].m_open = 105;
			build_links( trusted, nullptr, nullptr, nullptr );
			const bool blind_jump = blind && trusted.m_links.size( ) == 1 && trusted.m_links[ 0 ].m_block == 100;

			// the runner through the partner's pair three times: one hold, from
			// the first trip to the pair's first close; its block before
			// e - outcome_early (no shot), lag 0, the three trips up to it.
			replay_demo_t hold = partner_demo( );
			hold.m_gates.push_back( gate( "orange portal 1", gate_kind_t::portal, 100, 200, entry, 2 ) );
			hold.m_gates.push_back( gate( "orange portal 2", gate_kind_t::portal, 110, 180, exit, 2 ) );
			walk( hold, 1, 250, { -500.0f, 500.0f, 0.0f }, { -500.0f, 600.0f, 0.0f } );
			demos::robot_track_t runner = runner_track( );
			walk( runner, 1, 150, { -100.0f, 0.0f, 0.0f }, entry );
			walk( runner, 151, 159, exit, exit );
			walk( runner, 160, 160, entry, entry );
			walk( runner, 161, 170, exit, exit );
			build_links( hold, nullptr, nullptr, &runner );
			const link_t* held  = find_link( hold, link_kind_t::portal, link_side_t::hold );
			const bool    holds = count( hold, link_kind_t::portal, link_side_t::hold ) == 1 && held && held->m_used == 150 && held->m_end == 180 && held->m_lag == 0 &&
			                   held->m_block == 173 && held->m_uses == 3;

			// the pair ended by the partner's shot of portal 2, pressed at 175
			// (AT7): the block is before that press.
			replay_demo_t    shot = hold;
			demos::usercmd_t fire{ };
			fire.m_buttons             = button_attack2;
			shot.m_gates[ 1 ].m_portal = 2;
			shot.m_commands            = { { 160, 0, {} }, { 175, 0, fire }, { 176, 0, fire } };
			build_links( shot, nullptr, nullptr, &runner );
			const link_t* ended = find_link( shot, link_kind_t::portal, link_side_t::hold );
			const bool    shots = ended && ended->m_block == 174;

			// the partner in the air from before the trip to the pair's close
			// had jumped: no link (AT7: a hold is never committed).
			replay_demo_t jumped = hold;
			jumped.m_moments.clear( );
			walk( jumped, 1, 140, { -500.0f, 500.0f, 0.0f }, { -500.0f, 500.0f, 0.0f } );
			walk( jumped, 141, 190, { -500.0f, 500.0f, 0.0f }, { -500.0f, 500.0f, 2000.0f } );
			build_links( jumped, nullptr, nullptr, &runner );
			const bool committed = count( jumped, link_kind_t::portal, link_side_t::hold ) == 0;

			// a pair that never closes holds nothing.
			hold.m_gates[ 0 ].m_close = hold.m_gates[ 1 ].m_close = -1;
			build_links( hold, nullptr, nullptr, &runner );
			const bool unclosed = count( hold, link_kind_t::portal, link_side_t::hold ) == 0;

			if( !( waits && after_trip && blind_jump && holds && shots && committed && unclosed ) ) {
				std::printf( "    portal links: wait %d after trip %d blind jump %d hold %d shot %d committed %d unclosed %d\n", waits, after_trip, blind_jump, holds, shots, committed,
				             unclosed );
				print_links( "twice", twice );
				print_links( "wait", wait );
				print_links( "shot", shot );
				print_links( "jumped", jumped );
			}
			return waits && after_trip && blind_jump && holds && shots && committed && unclosed;
		}

		demos::carrier_use_t carried( std::int32_t tick, std::int32_t player, std::int32_t source, std::int32_t projector = 30,
		                              demos::carrier_kind_t kind = demos::carrier_kind_t::bridge ) {
			return { tick, tick + 20, player, kind, 400, projector, source };
		}

		gate_t portal( const char* name, std::int32_t entity, std::int32_t owner, std::int32_t number, std::int32_t open, std::int32_t close, const vector_t& at ) {
			gate_t one   = gate( name, gate_kind_t::portal, open, close, at, owner );
			one.m_entity = entity;
			one.m_portal = number;
			return one;
		}

		// the partner (orange) and the runner (blue) each with a pair: blue's
		// 10 and 11, orange's 20 and 21.
		replay_demo_t carrier_demo( ) {
			replay_demo_t demo = partner_demo( );
			demo.m_gates.push_back( portal( "blue portal 1", 10, 1, 1, 100, -1, { 0.0f, 0.0f, 0.0f } ) );
			demo.m_gates.push_back( portal( "blue portal 2", 11, 1, 2, 120, -1, { 500.0f, 0.0f, 0.0f } ) );
			demo.m_gates.push_back( portal( "orange portal 1", 20, 2, 1, 100, 300, { 0.0f, 500.0f, 0.0f } ) );
			demo.m_gates.push_back( portal( "orange portal 2", 21, 2, 2, 110, 280, { 500.0f, 500.0f, 0.0f } ) );
			walk( demo, 1, 400, { -500.0f, 0.0f, 0.0f }, { -400.0f, 0.0f, 0.0f } );
			return demo;
		}

		bool test_carrier_links( ) {
			// the partner on a bridge out of the runner's portal 11: a wait, p
			// the pair's later placement, c the use, entry the other portal.
			replay_demo_t wait = carrier_demo( );
			wait.m_carriers.push_back( carried( 150, 2, 11, 30, demos::carrier_kind_t::funnel ) );
			build_links( wait, nullptr, nullptr, nullptr );
			const link_t* used  = find_link( wait, link_kind_t::carrier, link_side_t::wait );
			const bool    waits = count( wait, link_kind_t::carrier, link_side_t::wait ) == 1 && used && used->m_made == 120 && used->m_used == 150 && used->m_funnel &&
			                   used->m_gates[ 0 ].m_entity == 10 && used->m_gates[ 1 ].m_entity == 11 && used->m_block == 149 && used->m_lag == std::min( 149 - 120, settle_cap );

			// out of the projector itself or the partner's own portal: none.
			replay_demo_t own = carrier_demo( );
			own.m_carriers.push_back( carried( 150, 2, -1 ) );
			own.m_carriers.push_back( carried( 160, 2, 21 ) );
			build_links( own, nullptr, nullptr, nullptr );
			const bool not_runners = std::none_of( own.m_links.begin( ), own.m_links.end( ), []( const link_t& link ) { return link.m_kind == link_kind_t::carrier; } );

			// the runner on the partner's pair twice: one hold, k the first use,
			// e the pair's first close.
			replay_demo_t hold = carrier_demo( );
			hold.m_carriers.push_back( carried( 150, 1, 20 ) );
			hold.m_carriers.push_back( carried( 200, 1, 21 ) );
			build_links( hold, nullptr, nullptr, nullptr );
			const link_t* held  = find_link( hold, link_kind_t::carrier, link_side_t::hold );
			const bool    holds = count( hold, link_kind_t::carrier, link_side_t::hold ) == 1 && held && held->m_used == 150 && held->m_end == 280 &&
			                   held->m_block >= 150 && held->m_block < 280 - outcome_early && held->m_lag == held->m_block - 150 && !held->m_funnel;

			// a pair that never closes holds nothing; no uses, no links.
			hold.m_gates[ 2 ].m_close = hold.m_gates[ 3 ].m_close = -1;
			build_links( hold, nullptr, nullptr, nullptr );
			replay_demo_t none = carrier_demo( );
			build_links( none, nullptr, nullptr, nullptr );
			const bool unclosed = count( hold, link_kind_t::carrier, link_side_t::hold ) == 0 && none.m_links.empty( );

			// a projector switched on at 200: c the partner's first use of its
			// bridge after that, not its meeting the projector.
			const meetings::meetings_t meetings;
			demos::map_io_t            io;
			replay_demo_t              switched  = carrier_demo( );
			gate_t                     projector = gate( "bridge", gate_kind_t::projector, 200, -1, { -450.0f, 0.0f, 0.0f } );
			projector.m_entity                   = 30;
			switched.m_gates.push_back( projector );
			switched.m_carriers.push_back( carried( 190, 2, -1 ) );
			switched.m_carriers.push_back( carried( 260, 2, -1 ) );
			build_links( switched, &meetings, &io, nullptr );
			const link_t* gated   = find_link( switched, link_kind_t::gate, link_side_t::wait );
			const bool    enabled = gated && gated->m_made == 200 && gated->m_used == 260 && gated->m_gates[ 0 ].m_entity == 30;

			if( !( waits && not_runners && holds && unclosed && enabled ) ) {
				std::printf( "    carrier links: wait %d own %d hold %d unclosed %d projector %d\n", waits, not_runners, holds, unclosed, enabled );
				print_links( "wait", wait );
				print_links( "hold", hold );
				print_links( "projector", switched );
			}
			return waits && not_runners && holds && unclosed && enabled;
		}

		// a door at x 1000 the partner walks into at 250, opened at 200.
		replay_demo_t door_demo( ) {
			replay_demo_t demo = partner_demo( );
			demo.m_gates.push_back( gate( "door_a", gate_kind_t::door, 200, -1, { 1000.0f, 0.0f, 0.0f } ) );
			walk( demo, 1, 300, { 0.0f, 0.0f, 0.0f }, { 1200.0f, 0.0f, 0.0f } );
			return demo;
		}

		bool gate_waits( replay_demo_t demo, const demos::map_io_t& io, const demos::robot_track_t& runner ) {
			const meetings::meetings_t meetings;
			build_links( demo, &meetings, &io, &runner );
			return count( demo, link_kind_t::gate, link_side_t::wait ) == 1;
		}

		bool test_gate_wait( ) {
			const meetings::meetings_t meetings;
			demos::map_io_t            buttoned;
			add_entity( buttoned, "prop_floor_button", "btn", { 500.0f, 500.0f, 0.0f }, { { "OnPressed", "relay", "Trigger" } } );
			add_entity( buttoned, "logic_relay", "relay", { }, { { "OnTrigger", "door_a-*", "Open" } } );
			add_entity( buttoned, "prop_dynamic", "door_a-door_lower", { 1000.0f, 0.0f, 0.0f } );

			// the runner's button opened it: a link, its lag the swing capped.
			demos::robot_track_t runner = runner_track( );
			runner.m_presses.push_back( press( 190, true, "btn" ) );
			replay_demo_t by_runner = door_demo( );
			build_links( by_runner, &meetings, &buttoned, &runner );
			const link_t* door        = find_link( by_runner, link_kind_t::gate, link_side_t::wait );
			const bool    runners     = door && door->m_made == 200 && door->m_used > 200 && door->m_lag == std::min( door->m_block - 200, settle_cap );
			const bool    capped_once = gate_waits( door_demo( ), buttoned, runner );

			// the partner's own press was the last, after the runner's: no
			// link. within outcome_late of the runner's, the runner's wins.
			demos::robot_track_t earlier = runner_track( );
			earlier.m_presses.push_back( press( 150, true, "btn" ) );
			replay_demo_t own = door_demo( );
			own.m_outcomes.push_back( outcome( 195, outcome_kind_t::press, "btn", 9 ) );
			const bool partners = !gate_waits( own, buttoned, earlier ) && gate_waits( own, buttoned, runner );

			// a trigger only the partner entered.
			demos::map_io_t triggered;
			add_entity( triggered, "trigger_once", "zone", { }, { { "OnStartTouch", "door_a-*", "Open" } } );
			triggered.m_entities.back( ).m_box  = true;
			triggered.m_entities.back( ).m_mins = { 100.0f, -50.0f, 0.0f };
			triggered.m_entities.back( ).m_maxs = { 200.0f, 50.0f, 50.0f };
			add_entity( triggered, "prop_dynamic", "door_a-door_lower", { 1000.0f, 0.0f, 0.0f } );
			const bool trigger = !gate_waits( door_demo( ), triggered, runner_track( ) );

			// nothing behind it (a laser catcher, a timer): a link.
			demos::map_io_t bare;
			add_entity( bare, "prop_dynamic", "door_a-door_lower", { 1000.0f, 0.0f, 0.0f } );
			const bool nobody = gate_waits( door_demo( ), bare, runner_track( ) );

			// a join's met input leads to it: the join's.
			replay_demo_t   joined = door_demo( );
			track_meeting_t meeting{ };
			copy_text( meeting.m_name, sizeof( meeting.m_name ), "airlock" );
			copy_text( meeting.m_target, sizeof( meeting.m_target ), "relay" );
			meeting.m_kind   = meetings::kind_t::airlock;
			meeting.m_box    = { meetings::robot_t::any, { 2000.0f, 2000.0f, 0.0f }, { 2100.0f, 2100.0f, 100.0f } };
			meeting.m_arrive = meeting.m_meet = 5000;
			joined.m_meetings.push_back( meeting );
			const bool join = !gate_waits( joined, buttoned, runner );

			const bool ok = runners && capped_once && partners && trigger && nobody && join;
			if( !ok )
				std::printf( "    gate wait: runner's %d %d partner's %d trigger %d nobody %d join %d\n", runners, capped_once, partners, trigger, nobody, join );
			return ok;
		}

		bool test_gate_hold_and_ready( ) {
			const meetings::meetings_t meetings;
			demos::map_io_t            io;
			add_entity( io, "prop_floor_button", "plate", { 0.0f, 0.0f, 0.0f }, { { "OnPressed", "door_a-*", "Open" } } );
			add_entity( io, "prop_button", "pedestal", { 0.0f, 0.0f, 0.0f }, { { "OnPressed", "door_b-*", "Open" } } );
			add_entity( io, "prop_dynamic", "door_a-door_lower", { 1000.0f, 0.0f, 0.0f } );
			add_entity( io, "prop_dynamic", "door_b-door_lower", { 1000.0f, 1000.0f, 0.0f } );

			// the partner stands on the plate from 100 to 202 while the runner
			// passes the door it holds open at 150.
			replay_demo_t hold = partner_demo( );
			walk( hold, 1, 300, { }, { } );
			hold.m_gates.push_back( gate( "door_a", gate_kind_t::door, 120, 210, { 1000.0f, 0.0f, 0.0f } ) );
			hold.m_outcomes.push_back( outcome( 100, outcome_kind_t::press, "plate", 9 ) );
			hold.m_outcomes.push_back( outcome( 202, outcome_kind_t::release, "plate", 9 ) );
			hold.m_presses.push_back( press( 100, true, "plate" ) );
			hold.m_presses.push_back( press( 200, false, "plate" ) );
			demos::robot_track_t passes = runner_track( );
			walk( passes, 1, 250, { 0.0f, 0.0f, 0.0f }, { 2000.0f, 0.0f, 0.0f } );
			build_links( hold, &meetings, &io, &passes );
			const link_t* held  = find_link( hold, link_kind_t::gate, link_side_t::hold );
			const bool    holds = held && held->m_end == 202 && held->m_used > 100 && held->m_used <= 202 && held->m_block < 202 - outcome_early &&
			                   held->m_lag == held->m_block - held->m_used && held->m_block > 100;
			demos::robot_track_t away = runner_track( );
			walk( away, 1, 250, { 0.0f, 5000.0f, 0.0f }, { 0.0f, 5000.0f, 0.0f } );
			build_links( hold, &meetings, &io, &away );
			const bool no_pass = count( hold, link_kind_t::gate, link_side_t::hold ) == 0;

			// the partner uses a timed pedestal at 100: the door opens at 110 and
			// closes by itself at 300; the runner passes it at about 200.
			replay_demo_t ready = partner_demo( );
			walk( ready, 1, 350, { }, { } );
			ready.m_gates.push_back( gate( "door_b", gate_kind_t::door, 110, 300, { 1000.0f, 1000.0f, 0.0f } ) );
			ready.m_outcomes.push_back( outcome( 100, outcome_kind_t::use, "pedestal", 8 ) );
			demos::robot_track_t comes = runner_track( );
			walk( comes, 1, 300, { 1000.0f, -1000.0f, 0.0f }, { 1000.0f, 2000.0f, 0.0f } );
			build_links( ready, &meetings, &io, &comes );
			const link_t* timed   = find_link( ready, link_kind_t::gate, link_side_t::ready );
			const bool    readies = timed && timed->m_used >= 110 && timed->m_used < 300 && timed->m_block >= 0 && timed->m_block < 100 && timed->m_reach > 0.0f && timed->m_lag == 0;
			// closed by the partner's own outcome: not timed.
			ready.m_outcomes.push_back( outcome( 298, outcome_kind_t::use, "pedestal", 8 ) );
			build_links( ready, &meetings, &io, &comes );
			const bool not_timed = count( ready, link_kind_t::gate, link_side_t::ready ) == 0;

			const bool ok = holds && no_pass && readies && not_timed;
			if( !ok ) {
				std::printf( "    gate hold and ready: hold %d no pass %d ready %d not timed %d\n", holds, no_pass, readies, not_timed );
				print_links( "hold", hold );
			}
			return ok;
		}

		bool test_join( ) {
			const meetings::meetings_t meetings;
			const demos::map_io_t      io;
			replay_demo_t              demo = partner_demo( );
			walk( demo, 1, 299, { }, { 990.0f, 0.0f, 0.0f } );
			walk( demo, 300, 340, { 1000.0f, 0.0f, 0.0f }, { 1040.0f, 0.0f, 0.0f } );
			walk( demo, 341, 400, { 1040.0f, 0.0f, 0.0f }, { 1040.0f, 0.0f, 0.0f } );
			walk( demo, 401, 450, { 1300.0f, 0.0f, 0.0f }, { 1500.0f, 0.0f, 0.0f } );
			demo.m_outcomes.push_back( outcome( 360, outcome_kind_t::portal, "orange portal 1" ) );
			track_meeting_t meeting{ };
			copy_text( meeting.m_name, sizeof( meeting.m_name ), "airlock" );
			meeting.m_kind   = meetings::kind_t::airlock;
			meeting.m_box    = { meetings::robot_t::any, { 1000.0f, -100.0f, 0.0f }, { 1100.0f, 100.0f, 100.0f } };
			meeting.m_arrive = 300;
			meeting.m_meet   = 350;
			demo.m_meetings.push_back( meeting );
			build_links( demo, &meetings, &io, nullptr );
			const link_t* join = find_link( demo, link_kind_t::join, link_side_t::wait );
			// b: the last grounded tick in the box after the outcome at 360;
			// the partner stood still there from 341: that is its loitering.
			const bool ok = join && join->m_made == 350 && join->m_used == 401 && join->m_block == 400 && join->m_loiter == 361 && join->m_lag == 50;
			if( !ok )
				print_links( "join", demo );
			return ok;
		}

		bool test_press( ) {
			// two buttons that count for a second, both for the manager.
			demos::map_io_t io;
			add_entity( io, "prop_button", "b1", { }, { { "OnPressed", "manager", "SetStateATrue" }, { "OnButtonReset", "manager", "SetStateAFalse" } } );
			io.m_entities.back( ).m_values.push_back( { "Delay", "1" } );
			add_entity( io, "prop_button", "b2", { 500.0f, 0.0f, 0.0f }, { { "OnPressed", "manager", "SetStateBTrue" }, { "OnButtonReset", "manager", "SetStateBFalse" } } );
			io.m_entities.back( ).m_values.push_back( { "Delay", "1" } );
			add_entity( io, "logic_coop_manager", "manager", { }, { { "OnChangeToAllTrue", "door", "Open" } } );

			replay_demo_t demo = partner_demo( );
			walk( demo, 1, 600, { }, { } );
			demo.m_outcomes.push_back( outcome( 500, outcome_kind_t::use, "b1", 8 ) );
			// the runner's button down at the partner's press: a link before it.
			demos::robot_track_t first = runner_track( );
			walk( first, 1, 600, { 500.0f, 0.0f, 0.0f }, { 500.0f, 0.0f, 0.0f } );
			first.m_presses.push_back( press( 490, true, "b2" ) );
			first.m_presses.push_back( press( 600, false, "b2" ) );
			build_links( demo, nullptr, &io, &first );
			const link_t* down  = find_link( demo, link_kind_t::press, link_side_t::wait );
			const bool    waits = down && down->m_used == 500 && down->m_made == 490 && down->m_block >= 0 && down->m_block < 500 && std::strcmp( down->m_target, "manager" ) == 0;

			// the runner pressing after, within the window: the distance kept.
			demos::robot_track_t after = runner_track( );
			walk( after, 1, 600, { 300.0f, 0.0f, 0.0f }, { 500.0f, 0.0f, 0.0f } );
			after.m_presses.push_back( press( 540, true, "b2" ) );
			build_links( demo, nullptr, &io, &after );
			const link_t* later   = find_link( demo, link_kind_t::press, link_side_t::wait );
			const bool    follows = later && later->m_made == 540 && later->m_reach > 0.0f;

			// long before, and up again: the group didn't fire.
			demos::robot_track_t early = runner_track( );
			walk( early, 1, 600, { 500.0f, 0.0f, 0.0f }, { 500.0f, 0.0f, 0.0f } );
			early.m_presses.push_back( press( 300, true, "b2" ) );
			early.m_presses.push_back( press( 310, false, "b2" ) );
			build_links( demo, nullptr, &io, &early );
			const bool unfired = count( demo, link_kind_t::press, link_side_t::wait ) == 0;

			const bool ok = waits && follows && unfired;
			if( !ok )
				std::printf( "    press: waits %d follows %d unfired %d\n", waits, follows, unfired );
			return ok;
		}

		// four buttons of one name on timers of 8 s, their listener nameless:
		// told apart by place, each heard by the branch it sets.
		bool test_press_same_name( ) {
			constexpr vector_t    places[]{ { }, { 500.0f, 0.0f, 0.0f }, { 1000.0f, 0.0f, 0.0f }, { 1500.0f, 0.0f, 0.0f } };
			constexpr const char* branches[]{ "branch_1", "branch_2", "branch_3", "branch_4" };
			demos::map_io_t       io;
			for( std::size_t index = 0; index < 4; ++index ) {
				add_entity( io, "prop_button", "race", places[ index ],
				            { { "OnPressed", "relay", "Trigger" }, { "OnPressed", branches[ index ], "SetValue", "1" }, { "OnButtonReset", branches[ index ], "SetValue", "0" } } );
				io.m_entities.back( ).m_values.push_back( { "Delay", "8" } );
			}
			add_entity( io, "logic_branch_listener", "", { }, { { "OnAllTrue", "race", "Lock" } } );
			for( const char* branch : branches )
				io.m_entities.back( ).m_values.push_back( { std::string{ "Branch0" } + branch[ 7 ], branch } );

			const auto by_runner = [ & ]( std::int32_t tick, std::int32_t button ) {
				demos::press_change_t one = press( tick, true, "race", 10 + button );
				one.m_position            = places[ button ];
				return one;
			};
			demos::robot_track_t runner = runner_track( );
			walk( runner, 1, 1500, { 500.0f, 0.0f, 0.0f }, { 1500.0f, 0.0f, 0.0f } );
			// each button is up again soon, its timer still running.
			for( const std::int32_t button : { 1, 3 } ) {
				runner.m_presses.push_back( by_runner( button == 1 ? 490 : 560, button ) );
				runner.m_presses.push_back( press( button == 1 ? 495 : 565, false, "race", 10 + button ) );
			}

			// the partner's 0 at 500, after the runner's 1, and 2 at 600, after its 3.
			replay_demo_t demo = partner_demo( );
			walk( demo, 1, 1500, { }, { } );
			demo.m_outcomes.push_back( outcome( 500, outcome_kind_t::use, "race", 10, places[ 0 ] ) );
			demo.m_outcomes.push_back( outcome( 600, outcome_kind_t::use, "race", 12, places[ 2 ] ) );
			replay_demo_t late = demo;
			replay_demo_t jump = demo;
			build_links( demo, nullptr, &io, &runner );
			const link_t* first  = find_link( demo, link_kind_t::press, link_side_t::wait );
			const link_t* second = first && first + 1 < demo.m_links.data( ) + demo.m_links.size( ) ? first + 1 : nullptr;
			const bool    heard  = count( demo, link_kind_t::press, link_side_t::wait ) == 2 && second && first->m_used == 500 && first->m_made == 490 && first->m_reach < 0.0f &&
			                   std::strcmp( first->m_target, "branch_2" ) == 0 && second->m_used == 600 && second->m_made == 560 && std::strcmp( second->m_target, "branch_4" ) == 0;

			// the runner's long run out at 1100.
			late.m_outcomes = { outcome( 1100, outcome_kind_t::use, "race", 12, places[ 2 ] ) };
			build_links( late, nullptr, &io, &runner );
			const bool ran_out = count( late, link_kind_t::press, link_side_t::wait ) == 0;

			// off the ground from 540 on, before the runner's press at 560: the
			// runner as near its button as it was at 540, not its press.
			jump.m_outcomes.erase( jump.m_outcomes.begin( ) );
			for( demos::demo_moment_t& moment : jump.m_moments )
				moment.m_position.m_z = moment.m_tick > 540 && moment.m_tick < 700 ? static_cast< float >( moment.m_tick - 540 ) * 5.0f : 0.0f;
			build_links( jump, nullptr, &io, &runner );
			const link_t* ahead = find_link( jump, link_kind_t::press, link_side_t::wait );
			const bool    near  = ahead && ahead->m_made == 560 && ahead->m_block <= 540 && ahead->m_block > 530 && ahead->m_reach > 0.0f && ahead->m_place.m_x == 1500.0f;

			const bool ok = heard && ran_out && near;
			if( !ok ) {
				std::printf( "    press same name: heard %d ran out %d near %d\n", heard, ran_out, near );
				print_links( "press same name", demo );
				print_links( "in the air", jump );
			}
			return ok;
		}

		// the partner's shot at 244 (up at 250) from x 0 to x 2000 through the
		// fizzler at x 1000, which the runner's plate put out at 200.
		bool test_gate_shot( ) {
			const meetings::meetings_t meetings;
			demos::map_io_t            io;
			add_entity( io, "prop_floor_button", "plate", { 0.0f, 500.0f, 0.0f }, { { "OnPressed", "fizzler", "Disable" } } );
			// two of one name: the shot's is the second.
			for( const float height : { 500.0f, 0.0f } ) {
				add_entity( io, "trigger_portal_cleanser", "fizzler", { 1000.0f, 0.0f, height } );
				io.m_entities.back( ).m_box  = true;
				io.m_entities.back( ).m_mins = { 999.0f, -64.0f, height };
				io.m_entities.back( ).m_maxs = { 1001.0f, 64.0f, height + 128.0f };
			}
			demos::robot_track_t runner = runner_track( );
			walk( runner, 1, 300, { 0.0f, 500.0f, 0.0f }, { 0.0f, 500.0f, 0.0f } );
			runner.m_presses.push_back( press( 195, true, "plate" ) );
			const auto shot = [ & ]( std::int32_t tick, const vector_t& at, bool own ) {
				replay_demo_t demo = partner_demo( );
				walk( demo, 1, 300, { }, { } );
				demo.m_gates.push_back( gate( "fizzler", gate_kind_t::fizzler, 200, 260, { 1000.0f, 0.0f, 64.0f } ) );
				demo.m_outcomes.push_back( outcome( tick, outcome_kind_t::portal, "orange portal 1", -1, at ) );
				if( own )
					demo.m_outcomes.push_back( outcome( 199, outcome_kind_t::press, "plate", 9 ) );
				build_links( demo, &meetings, &io, own ? nullptr : &runner );
				return demo;
			};
			const replay_demo_t through = shot( 250, { 2000.0f, 0.0f, 64.0f }, false );
			const link_t*       wait    = find_link( through, link_kind_t::gate, link_side_t::wait );
			const bool          waits   = wait && wait->m_made == 200 && wait->m_used == 244 && wait->m_block == 243 && wait->m_lag == 1;
			// beside it, short of it, after it was on again, or its own plate.
			const bool none = count( shot( 250, { 2000.0f, 200.0f, 64.0f }, false ), link_kind_t::gate, link_side_t::wait ) == 0 &&
			                  count( shot( 250, { 900.0f, 0.0f, 64.0f }, false ), link_kind_t::gate, link_side_t::wait ) == 0 &&
			                  count( shot( 280, { 2000.0f, 0.0f, 64.0f }, false ), link_kind_t::gate, link_side_t::wait ) == 0 &&
			                  count( shot( 250, { 2000.0f, 0.0f, 64.0f }, true ), link_kind_t::gate, link_side_t::wait ) == 0;
			if( !( waits && none ) ) {
				std::printf( "    gate shot: waits %d none %d\n", waits, none );
				print_links( "through", through );
			}
			return waits && none;
		}

		bool test_object( ) {
			replay_demo_t demo = partner_demo( );
			walk( demo, 1, 500, { }, { 500.0f, 0.0f, 0.0f } );
			partner_held_t held{ };
			held.m_entity = 7;
			held.m_from   = 400;
			held.m_to     = 450;
			held.m_path.push_back( { 400, { 400.0f, 0.0f, 0.0f }, { }, { }, 0u, 0u, 400 } );
			demo.m_held.push_back( held );
			build_links( demo, nullptr, nullptr, nullptr );
			const bool none = count( demo, link_kind_t::object, link_side_t::wait ) == 0;

			demos::taken_t taken{ };
			taken.m_entity = 7;
			taken.m_tick   = 300;
			demo.m_taken.push_back( taken );
			build_links( demo, nullptr, nullptr, nullptr );
			const link_t* brought = find_link( demo, link_kind_t::object, link_side_t::wait );
			const bool    ok      = none && brought && brought->m_made == 300 && brought->m_used == 400 && brought->m_block == 399;
			if( !ok )
				print_links( "object", demo );
			return ok;
		}

		bool test_contact( ) {
			// standing on the runner from 200; side by side on the ground at
			// 400; touching in the air at 600, the 1/32 apart the game keeps them.
			replay_demo_t demo = partner_demo( );
			walk( demo, 1, 800, { }, { } );
			demos::robot_track_t partner = runner_track( );
			partner.m_robot              = robot_t::orange;
			partner.m_grounds            = { { 1, 0 }, { 200, 1 }, { 250, 0 }, { 590, -1 }, { 620, 0 } };
			demos::robot_track_t runner  = runner_track( );
			walk( runner, 1, 380, { 500.0f, 0.0f, 0.0f }, { 500.0f, 0.0f, 0.0f } );
			walk( runner, 381, 420, { 20.0f, 0.0f, 0.0f }, { 20.0f, 0.0f, 0.0f } );
			walk( runner, 421, 590, { 500.0f, 0.0f, 0.0f }, { 500.0f, 0.0f, 0.0f } );
			walk( runner, 591, 800, { 32.031f, 0.0f, 0.0f }, { 32.031f, 0.0f, 0.0f } );
			build_links( demo, nullptr, nullptr, &runner, &partner );
			std::vector< std::int32_t > waits;
			for( const link_t& link : demo.m_links ) {
				if( link.m_kind == link_kind_t::contact && link.m_side == link_side_t::wait )
					waits.push_back( link.m_used );
			}
			bool partner_side = waits == std::vector< std::int32_t >{ 200, 591 };

			// #1516: the place on the runner comes from the packets the ground
			// came in (the partner's demo), not the runner's own late ones.
			replay_demo_t        seen_demo = partner_demo( );
			demos::robot_track_t seen      = runner_track( );
			walk( seen_demo, 1, 800, { }, { } );
			walk( seen, 1, 800, { 30.0f, 0.0f, 0.0f }, { 30.0f, 0.0f, 0.0f } );
			build_links( seen_demo, nullptr, nullptr, &runner, &partner, &seen );
			const link_t* on = find_link( seen_demo, link_kind_t::contact, link_side_t::wait );
			partner_side     = partner_side && on && on->m_used == 200 && on->m_place.m_x == 30.0f;

			// the runner on the partner from 700 to 720; the partner moves
			// away at 730.
			replay_demo_t held = partner_demo( );
			walk( held, 1, 729, { }, { } );
			walk( held, 730, 800, { 100.0f, 0.0f, 0.0f }, { 200.0f, 0.0f, 0.0f } );
			demos::robot_track_t rider = runner_track( );
			walk( rider, 1, 800, { 0.0f, 0.0f, 72.0f }, { 0.0f, 0.0f, 72.0f } );
			rider.m_grounds = { { 1, 0 }, { 700, 2 }, { 720, 0 } };
			build_links( held, nullptr, nullptr, &rider, nullptr );
			const link_t* hold  = find_link( held, link_kind_t::contact, link_side_t::hold );
			const bool    rides = hold && hold->m_used == 700 && hold->m_end == 730 && hold->m_block == 729 && hold->m_lag == 29;
			const bool    ok    = partner_side && rides;
			if( !ok ) {
				std::printf( "    contact: partner side %d rides %d\n", partner_side, rides );
				print_links( "contact", demo );
			}
			return ok;
		}

		bool test_gate_values( ) {
			// a door's sequence values while open, a fizzler's disabled 1, and
			// every gate's entity.
			std::vector< demos::gate_change_t > changes;
			const auto                          change = [ & ]( std::int32_t tick, std::int32_t entity, gate_kind_t kind, demos::gate_prop_t prop, std::int64_t value, const char* name ) {
                demos::gate_change_t one{ };
                one.m_tick   = tick;
                one.m_entity = entity;
                one.m_kind   = kind;
                one.m_prop   = prop;
                one.m_value  = value;
                copy_text( one.m_name, sizeof( one.m_name ), name );
                changes.push_back( one );
			};
			change( 100, 40, gate_kind_t::door, demos::gate_prop_t::sequence, 3, "door_a-door_lower" );
			change( 101, 41, gate_kind_t::door, demos::gate_prop_t::sequence, 4, "door_a-door_upper" );
			change( 150, 50, gate_kind_t::fizzler, demos::gate_prop_t::disabled, 1, "fizz" );
			change( 160, 60, gate_kind_t::projector, demos::gate_prop_t::enabled, 1, "bridge" );
			change( 200, 40, gate_kind_t::door, demos::gate_prop_t::sequence, 1, "door_a-door_lower" );
			const std::vector< gate_t > gates = demos::gates_from( changes );
			const bool                  ok    = gates.size( ) == 3 && gates[ 0 ].m_entity == 40 && gates[ 0 ].m_prop == demos::gate_prop_t::sequence && gates[ 0 ].m_value_count == 2 &&
			                gates[ 0 ].m_values[ 0 ] == 3 && gates[ 0 ].m_values[ 1 ] == 4 && gates[ 0 ].m_close == 200 && gates[ 1 ].m_entity == 50 && gates[ 1 ].m_value_count == 1 &&
			                gates[ 1 ].m_values[ 0 ] == 1 && gates[ 2 ].m_kind == gate_kind_t::projector && gates[ 2 ].m_prop == demos::gate_prop_t::enabled;
			if( !ok )
				std::printf( "    gate values: %zu gates\n", gates.size( ) );
			return ok;
		}

		// ---- the world record demos -----------------------------------------------------

		// ticks of a guest's demo may be off by its packet step.
		bool near_tick( std::int32_t tick, std::int32_t wanted ) noexcept {
			return std::abs( tick - wanted ) <= outcome_late;
		}

		const link_t* portal_link( const replay_demo_t& demo, link_side_t side, std::int32_t used ) {
			for( const link_t& link : demo.m_links ) {
				if( link.m_kind == link_kind_t::portal && link.m_side == side && near_tick( link.m_used, used ) )
					return &link;
			}
			return nullptr;
		}

		bool has_join( const replay_demo_t& demo, const char* name ) {
			return std::any_of( demo.m_links.begin( ), demo.m_links.end( ), [ & ]( const link_t& link ) {
				return link.m_kind == link_kind_t::join && std::strcmp( demo.m_meetings[ static_cast< std::size_t >( link.m_meeting ) ].m_name, name ) == 0;
			} );
		}

		// a portal hold from k to e, lag 0 (AT7).
		bool hold_is( const link_t* hold, std::int32_t k, std::int32_t e ) {
			return hold && near_tick( hold->m_used, k ) && near_tick( hold->m_end, e ) && hold->m_lag == 0 && hold->m_uses >= 1;
		}

		bool contact_near( const replay_demo_t& demo, link_side_t side, std::int32_t from, std::int32_t to ) {
			return std::any_of( demo.m_links.begin( ), demo.m_links.end( ), [ & ]( const link_t& link ) {
				return link.m_kind == link_kind_t::contact && link.m_side == side && link.m_used >= from && link.m_used <= to;
			} );
		}

		struct pair_t {
			const char* m_name;
			const char* m_partner;
			const char* m_runner;
			bool ( *m_check )( const replay_demo_t& demo, const demos::robot_track_t& runner, const demos::robot_track_t& partner );
		};

		bool laser_crusher( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			for( const link_t& link : demo.m_links ) {
				if( link.m_kind == link_kind_t::portal )
					return false;
			}
			for( const link_t& link : demo.m_links ) {
				const track_meeting_t* meeting = link.m_kind == link_kind_t::join ? &demo.m_meetings[ static_cast< std::size_t >( link.m_meeting ) ] : nullptr;
				path_t                 at{ };
				if( meeting && std::strcmp( meeting->m_name, "team_door" ) == 0 && link.m_block > 876 && path_at( demo.m_moments, link.m_block, at ) &&
				    in_box( meeting->m_box, at.m_position ) )
					return true;
			}
			return false;
		}

		// orange walks through @exit_door (on the team door box's edge) beside
		// blue after the meet: it stands in the box with its hull clear of
		// the door, not halfway through it (#1546).
		bool cooperative_polarity( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			const auto door = std::find_if( demo.m_gates.begin( ), demo.m_gates.end( ), []( const demos::gate_t& gate ) {
				return std::strcmp( gate.m_name, "@exit_door" ) == 0;
			} );
			for( const link_t& link : demo.m_links ) {
				const track_meeting_t* meeting = link.m_kind == link_kind_t::join ? &demo.m_meetings[ static_cast< std::size_t >( link.m_meeting ) ] : nullptr;
				path_t                 at{ };
				if( door != demo.m_gates.end( ) && meeting && std::strcmp( meeting->m_name, "team_door" ) == 0 && path_at( demo.m_moments, link.m_block, at ) )
					return in_box( meeting->m_box, at.m_position ) && !meets( { false, { }, { }, door->m_position }, at.m_position );
			}
			return false;
		}

		bool flings( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			const link_t* wait    = portal_link( demo, link_side_t::wait, 928 );
			const bool    through = wait && wait->m_made == 921 && wait->m_used == 928 && std::strcmp( wait->m_gates[ 0 ].m_name, "blue portal 2" ) == 0 &&
			                     wait->m_gates[ 0 ].m_open == 893 && std::strcmp( wait->m_gates[ 1 ].m_name, "blue portal 1" ) == 0 && wait->m_gates[ 1 ].m_open == 921;
			// both walking to the exit, side by side: no contact.
			// orange's hold for blue's trip at 619 stands at 685, one trip (AT7).
			const link_t* hold = portal_link( demo, link_side_t::hold, 619 );
			return hold_is( hold, 619, 709 ) && hold->m_block == 685 && hold->m_uses == 1 && has_join( demo, "airlock_2" ) && through &&
			       !contact_near( demo, link_side_t::wait, 1085, 1108 );
		}

		bool flings_other_way( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return portal_link( demo, link_side_t::wait, 618 ) && hold_is( portal_link( demo, link_side_t::hold, 929 ), 929, 979 );
		}

		// orange holds blue's way through its pairs at 765 (b 780) and 836, the
		// second's block before orange's shot that ends it (its command at
		// 863); blue's trip at 793 has orange in the air: no link (AT7).
		bool vertical_flings( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			const link_t* first  = portal_link( demo, link_side_t::hold, 765 );
			const link_t* second = portal_link( demo, link_side_t::hold, 836 );
			return hold_is( first, 765, 783 ) && first->m_block == 780 && hold_is( second, 836, 867 ) && second->m_block >= 836 && second->m_block < 863 &&
			       !portal_link( demo, link_side_t::hold, 793 );
		}

		bool bridge_testing( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			const link_t* wait = portal_link( demo, link_side_t::wait, 1708 );
			// ground at 1702, blue's portal 1703: within a packet step, so it waits.
			// blue through orange's pair at 2235 and again at 2353: the second
			// counts when the block is after it (AT7).
			const link_t* hold = portal_link( demo, link_side_t::hold, 2235 );
			return wait && near_tick( wait->m_made, 1703 ) && wait->m_block >= 0 && count( demo, link_kind_t::portal, link_side_t::hold ) == 1 && hold_is( hold, 2235, 2471 ) &&
			       hold->m_uses == ( hold->m_block >= 2353 ? 2 : 1 );
		}

		// orange in the air from 613 to blue's pair of 649, through it at
		// 658: committed (#1516); its wait on blue's bridge at 676 stands.
		bool bridge_repulsion( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			const link_t* trip   = portal_link( demo, link_side_t::wait, 658 );
			const link_t* bridge = nullptr;
			for( const link_t& link : demo.m_links ) {
				if( link.m_kind == link_kind_t::carrier && link.m_side == link_side_t::wait && near_tick( link.m_used, 676 ) )
					bridge = &link;
			}
			return trip && near_tick( trip->m_made, 649 ) && trip->m_block == -1 && bridge && bridge->m_block >= 0;
		}

		// a carrier link of a side used near a tick.
		const link_t* carrier_link( const replay_demo_t& demo, link_side_t side, std::int32_t used ) {
			for( const link_t& link : demo.m_links ) {
				if( link.m_kind == link_kind_t::carrier && link.m_side == side && near_tick( link.m_used, used ) )
					return &link;
			}
			return nullptr;
		}

		std::size_t carriers( const replay_demo_t& demo ) {
			return count( demo, link_kind_t::carrier, link_side_t::wait ) + count( demo, link_kind_t::carrier, link_side_t::hold );
		}

		// orange's bridge out of blue's portal at 1063, blue on orange's at 650 and 1017.
		bool wall_block( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			const link_t* held = carrier_link( demo, link_side_t::hold, 650 );
			return held && near_tick( held->m_end, 928 ) && carrier_link( demo, link_side_t::hold, 1017 ) && carrier_link( demo, link_side_t::wait, 1063 ) &&
			       carriers( demo ) == 3;
		}

		bool catapult_2( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return carrier_link( demo, link_side_t::wait, 714 ) && count( demo, link_kind_t::carrier, link_side_t::wait ) == 1;
		}

		bool catapult_2_blue( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return carrier_link( demo, link_side_t::wait, 1065 ) && carrier_link( demo, link_side_t::wait, 1119 ) && count( demo, link_kind_t::carrier, link_side_t::wait ) == 3;
		}

		// blue off the ground at 768 for orange's pair of 790, through it at
		// 793: committed (#1516).
		bool wall_intro( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			const link_t* trip = portal_link( demo, link_side_t::wait, 793 );
			return trip && trip->m_block == -1 && carrier_link( demo, link_side_t::wait, 819 ) && carrier_link( demo, link_side_t::wait, 867 ) && carrier_link( demo, link_side_t::wait, 1239 ) &&
			       count( demo, link_kind_t::carrier, link_side_t::hold ) == 0;
		}

		bool turret_walls( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return carrier_link( demo, link_side_t::wait, 1165 ) && carriers( demo ) == 1;
		}

		// bridges only out of each robot's own portals.
		bool catapult_wall_intro( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return carriers( demo ) == 0;
		}

		bool fling_crushers( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			const link_t* wait = portal_link( demo, link_side_t::wait, 958 );
			// transition_exit_doorway_1 (687) follows orange's own press;
			// transition_exit_doorway_2 (966) orange's use at 968, within
			// outcome_late: neither is a gate link. side by side at the exit: no contact.
			const bool doors = std::none_of( demo.m_links.begin( ), demo.m_links.end( ), [ & ]( const link_t& link ) {
				return link.m_kind == link_kind_t::gate && std::strncmp( link.m_gates[ 0 ].m_name, "transition_exit_doorway", 23 ) == 0;
			} );
			return wait && near_tick( wait->m_made, 941 ) && has_join( demo, "team_door" ) && doors && !contact_near( demo, link_side_t::wait, 1186, 1210 );
		}

		bool buttons( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return hold_is( portal_link( demo, link_side_t::hold, 755 ), 755, 954 ) && has_join( demo, "entry_airlock" ) &&
			       !contact_near( demo, link_side_t::wait, 1324, 1348 );
		}

		// orange stands on blue at 1244.
		bool come_along( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& partner ) {
			return std::any_of( demo.m_links.begin( ), demo.m_links.end( ), [ & ]( const link_t& link ) {
				return link.m_kind == link_kind_t::contact && near_tick( link.m_used, 1244 ) && demos::ground_at( partner, link.m_used ) == 1;
			} );
		}

		// blue lands on orange at 1121 and stays there to the end: orange
		// never moves away, so nothing is held. orange touches blue in the
		// air at 1082.
		bool laser_funnel( const replay_demo_t& demo, const demos::robot_track_t& runner, const demos::robot_track_t& partner ) {
			const link_t* bump = nullptr;
			for( const link_t& link : demo.m_links ) {
				if( link.m_kind == link_kind_t::contact && link.m_side == link_side_t::wait && near_tick( link.m_used, 1082 ) )
					bump = &link;
			}
			return demos::ground_at( runner, 1121 ) == 2 && count( demo, link_kind_t::contact, link_side_t::hold ) == 0 && bump &&
			       demos::ground_at( partner, bump->m_used ) < 0;
		}

		// the touch at 664 has orange in the air, the one at 956 has it
		// standing on a ledge by a portal, the portal's copy of the world, not blue.
		bool multifling( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& partner ) {
			return contact_near( demo, link_side_t::wait, 658, 670 ) && demos::ground_at( partner, 664 ) < 0 && !contact_near( demo, link_side_t::wait, 950, 966 ) &&
			       demos::ground_at( partner, 958 ) == 0;
		}

		// blue passes @exit_door at 1381; the door opened at 1202 (sequence 1)
		// and went on to its open idle (2) at 1310, which isn't its closing.
		bool speed_fling_blue( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return std::any_of( demo.m_links.begin( ), demo.m_links.end( ), [ & ]( const link_t& link ) {
				const demos::gate_t& door = link.m_gates[ 0 ];
				return link.m_kind == link_kind_t::gate && std::strcmp( door.m_name, "@exit_door" ) == 0 && door.m_value_count == 2 && door.m_values[ 0 ] == 1 &&
				       door.m_values[ 1 ] == 2;
			} );
		}

		// orange leaves the ground at 832 over the panels blue's button
		// turns, which move at 864: a jump it trusted them for, committed.
		bool speed_catch_orange( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return std::any_of( demo.m_links.begin( ), demo.m_links.end( ), [ & ]( const link_t& link ) {
				return link.m_kind == link_kind_t::gate && link.m_side == link_side_t::wait && std::strcmp( link.m_gates[ 0 ].m_name, "rot_door_floor_1" ) == 0 &&
				       link.m_made == 864 && link.m_block < 0;
			} );
		}

		// the dropper's cube, on a timer from the map's spawn, lies at its
		// foot from 501; orange takes it at 567: it waits for it.
		bool catapult_catch_orange( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return std::any_of( demo.m_links.begin( ), demo.m_links.end( ), [ & ]( const link_t& link ) {
				return link.m_kind == link_kind_t::object && link.m_side == link_side_t::wait && link.m_made == 501 && link.m_used == 567 && link.m_block >= 0;
			} );
		}

		// every gel link of the partner waits on the sprayer, with the runner's
		// pair its stream went through ("": none of the runner's), from made on.
		bool gel_from( const replay_demo_t& demo, const char* sprayer, const char* entry, const char* exit, std::int32_t made ) {
			std::size_t gels{ };
			for( const link_t& link : demo.m_links ) {
				if( link.m_kind != link_kind_t::gel )
					continue;
				++gels;
				if( std::strcmp( link.m_source.m_name, sprayer ) != 0 || std::strcmp( link.m_gates[ 0 ].m_name, entry ) != 0 || std::strcmp( link.m_gates[ 1 ].m_name, exit ) != 0 ||
				    ( made >= 0 && link.m_made != made ) )
					return false;
			}
			return gels > 0;
		}

		// the speed gel blue runs on came through orange's floor portal under
		// paint_speed_2 (on 1788) and out of its wall portal (1776).
		bool vault_entrance_blue( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return gel_from( demo, "paint_speed_2", "orange portal 2", "orange portal 1", 1788 );
		}

		// paint_sprayer2 (on 672) into orange's floor portal, out of its wall
		// portal (727), then through blue's own pair.
		bool speed_catch_blue( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return gel_from( demo, "paint_sprayer2", "orange portal 2", "orange portal 1", 727 );
		}

		// the three speed runs on gel paint_sprayer1 sprays through blue's own
		// portals: the sprayer alone.
		bool speed_fling_blue_gel( const replay_demo_t& demo, const demos::robot_track_t&, const demos::robot_track_t& ) {
			return gel_from( demo, "paint_sprayer1", "", "", 612 );
		}

		bool test_world_records( ) {
			constexpr pair_t pairs[]{
			    { "Laser Crusher", "156179", "156180", laser_crusher },
			    { "Cooperative Polarity", "85112", "85113", cooperative_polarity },
			    { "Flings", "131850", "131849", flings },
			    { "Flings, blue", "131849", "131850", flings_other_way },
			    { "Vertical Flings", "95164", "95163", vertical_flings },
			    { "Bridge Testing", "129453", "129454", bridge_testing },
			    { "Bridge Repulsion", "63893", "63892", bridge_repulsion },
			    { "Fling Crushers", "124194", "124195", fling_crushers },
			    { "Buttons", "111780", "111781", buttons },
			    { "Come Along", "126673", "", come_along },
			    { "Laser + Funnel", "187336", "187335", laser_funnel },
			    { "Multifling", "139388", "139389", multifling },
			    { "Wall Block", "111165", "111166", wall_block },
			    { "Catapult 2", "84831", "84830", catapult_2 },
			    { "Catapult 2, blue", "84830", "84831", catapult_2_blue },
			    { "Wall Intro", "158705", "158704", wall_intro },
			    { "Turret Walls", "106472", "106471", turret_walls },
			    { "Catapult Wall Intro", "144537", "144538", catapult_wall_intro },
			    { "Speed Fling, blue", "144628", "144627", speed_fling_blue },
			    { "Speed Catch", "151102", "151101", speed_catch_orange },
			    { "Catapult Catch", "56452", "56453", catapult_catch_orange },
			    { "Vault Entrance, blue", "175094", "175095", vault_entrance_blue },
			    { "Speed Catch, blue", "151101", "151102", speed_catch_blue },
			    { "Speed Fling, blue gel", "144628", "144627", speed_fling_blue_gel },
			};
			bool ok = true;
			int  ran{ };
			for( const pair_t& pair : pairs ) {
				replay_demo_t        demo;
				demos::robot_track_t runner, partner;
				demos::map_io_t      io;
				if( !board_links( pair.m_partner, pair.m_runner, demo, runner, partner, io ) ) {
					std::printf( "    world record links: %s skipped (no P2SR_TEST_DEMOS demos or P2SR_TEST_GAME map)\n", pair.m_name );
					continue;
				}
				++ran;
				const bool right = pair.m_check( demo, runner, partner );
				if( !right )
					print_links( pair.m_name, demo );
				ok = ok && right;
			}
			std::printf( "    world record links: %d of %zu pairs ran\n", ran, sizeof( pairs ) / sizeof( pairs[ 0 ] ) );
			return ok;
		}

		// ---- 11: gel ---------------------------------------------------------------------

		// a robot falling at 600 onto the floor at tick 12 and leaving it as
		// fast (a bounce), a moment every 3 ticks; the floor under it only at 12.
		void bounce_onto( replay_demo_t& demo, demos::robot_track_t& track ) {
			for( std::int32_t tick = 0; tick <= 24; tick += 3 ) {
				const float time = static_cast< float >( std::abs( tick - 12 ) ) / 60.0f;
				demo.m_moments.push_back( { tick, { 0.0f, 0.0f, 600.0f * time - 300.0f * time * time }, { }, { }, 0u, 0u, tick } );
			}
			track.m_grounds = { { 12, 0 }, { 13, -1 } };
		}

		bool test_gel( ) {
			bool       ok          = true;
			const auto expect_true = []( bool right, const char* what ) {
				if( !right )
					std::printf( "    gel: wrong: %s\n", what );
				return right;
			};

			demos::map_io_t sprayed;
			add_entity( sprayed, "info_paint_sprayer", "sprayer", { } );

			// a bounce: one bounce move, on the floor it left; a gel link
			// with a sprayer in the map, none without.
			{
				replay_demo_t        demo = partner_demo( );
				demos::robot_track_t track;
				bounce_onto( demo, track );
				std::vector< gel_move_t > moves;
				gel_moves( demo.m_moments, track, sprayed, 0, moves );
				ok = expect_true( moves.size( ) == 1 && moves[ 0 ].m_tick == 15 && moves[ 0 ].m_power == bounce_gel && moves[ 0 ].m_place.m_z == 0.0f,
				                  "a bounce off the floor is a bounce gel move" ) &&
				     ok;
				build_links( demo, nullptr, &sprayed, nullptr, &track );
				ok = expect_true( demo.m_links.size( ) == 1 && demo.m_links[ 0 ].m_kind == link_kind_t::gel && demo.m_links[ 0 ].m_power == bounce_gel &&
				                      demo.m_links[ 0 ].m_side == link_side_t::wait && !demo.m_links[ 0 ].m_source.m_name[ 0 ],
				                  "a bounce in a map with a sprayer waits for the gel, with no sprayer switched on: at its place" ) &&
				     ok;
				demos::map_io_t bare;
				demo.m_links.clear( );
				build_links( demo, nullptr, &bare, nullptr, &track );
				ok = expect_true( demo.m_links.empty( ), "no gel link without a sprayer in the map" ) && ok;
			}

			// it stands up in the air: its feet drop, no bounce.
			{
				replay_demo_t        demo = partner_demo( );
				demos::robot_track_t track;
				bounce_onto( demo, track );
				for( std::int32_t tick = 0; tick <= 24; ++tick ) {
					demos::track_moment_t moment{ };
					moment.m_tick   = tick;
					moment.m_ducked = tick < 14;
					track.m_moments.push_back( moment );
				}
				std::vector< gel_move_t > moves;
				gel_moves( demo.m_moments, track, sprayed, 0, moves );
				ok = expect_true( moves.empty( ), "standing up in the air is no gel move" ) && ok;
			}

			// a step up a ledge: up 8 in a moment, standing all along.
			{
				replay_demo_t        demo = partner_demo( );
				demos::robot_track_t track;
				for( std::int32_t tick = 0; tick <= 24; tick += 3 )
					demo.m_moments.push_back( { tick, { 0.0f, 0.0f, tick >= 12 ? 8.0f : 0.0f }, { }, { }, 0u, 0u, tick } );
				track.m_grounds = { { 0, 0 } };
				std::vector< gel_move_t > moves;
				gel_moves( demo.m_moments, track, sprayed, 0, moves );
				ok = expect_true( moves.empty( ), "a step up is no gel move" ) && ok;
			}

			// running at 400 on the floor for 8 moments: one speed move.
			{
				replay_demo_t        demo = partner_demo( );
				demos::robot_track_t track;
				walk( demo, 0, 30, { 0.0f, 0.0f, 0.0f }, { 200.0f, 0.0f, 0.0f } );
				track.m_grounds = { { 0, 0 } };
				std::vector< gel_move_t > moves;
				gel_moves( demo.m_moments, track, sprayed, 0, moves );
				ok = expect_true( moves.size( ) == 1 && moves[ 0 ].m_power == speed_gel && moves[ 0 ].m_tick == 1, "a run faster than walking is a speed gel move" ) && ok;
			}

			// a guest's on gel, its server's steps uneven (Vault Entrance's
			// orange, 175095, from 1904): one move. sliding out of a fling: none.
			{
				const auto moves_of = [ & ]( std::initializer_list< std::pair< std::int32_t, float > > steps ) {
					replay_demo_t        demo = partner_demo( );
					demos::robot_track_t track;
					track.m_grounds = { { 0, 0 } };
					demo.m_moments.clear( );
					demos::demo_moment_t moment{ };
					for( const auto& [ ticks, moved ] : steps ) {
						moment.m_tick += ticks;
						moment.m_position.m_x += moved;
						demo.m_moments.push_back( moment );
					}
					std::vector< gel_move_t > moves;
					gel_moves( demo.m_moments, track, sprayed, 0, moves );
					return moves;
				};
				const std::vector< gel_move_t > moves = moves_of( { { 1, 0.0f }, { 3, 35.1f }, { 3, 21.0f }, { 3, 43.8f }, { 3, 23.0f }, { 4, 48.6f }, { 2, 26.2f }, { 4, 57.1f }, { 2, 31.5f }, { 3, 68.1f }, { 3, 35.4f }, { 3, 71.7f } } );
				ok                                    = expect_true( moves.size( ) == 1 && moves[ 0 ].m_power == speed_gel, "a run on gel in uneven steps is one speed gel move" ) && ok;
				ok                                    = expect_true( moves_of( { { 1, 0.0f }, { 3, 60.0f }, { 3, 50.0f }, { 3, 42.0f }, { 3, 35.0f }, { 3, 29.0f }, { 3, 24.0f }, { 3, 20.0f }, { 3, 16.0f }, { 3, 13.0f } } ).empty( ),
				                                                     "sliding to a stop is no gel move" ) &&
				     ok;
			}

			// its source (#1521): speed gel switched on at 10 straight down onto
			// blue's (the runner's) floor portal, out of its wall portal placed
			// at 12; orange's own portal by blue's and a bounce sprayer switched
			// on later don't count. The link waits on the sprayer and blue's
			// pair, made when the last of them stood.
			{
				replay_demo_t        demo = partner_demo( );
				demos::robot_track_t track;
				walk( demo, 40, 70, { 0.0f, 0.0f, 0.0f }, { 200.0f, 0.0f, 0.0f } );
				track.m_grounds = { { 0, 0 } };
				demos::map_io_t io;
				add_entity( io, "info_paint_sprayer", "speed", { 500.0f, 0.0f, 400.0f } );
				io.m_entities.back( ).m_values = { { "angles", "90 0 0" }, { "PaintType", "2" } };
				add_entity( io, "info_paint_sprayer", "bounce", { 500.0f, 0.0f, 400.0f } );
				io.m_entities.back( ).m_values = { { "angles", "90 0 0" } };
				gate_t floor                   = gate( "blue portal 1", gate_kind_t::portal, 5, -1, { 500.0f, 4.0f, 0.0f }, 1 );
				gate_t wall                    = gate( "blue portal 2", gate_kind_t::portal, 12, -1, { -200.0f, 0.0f, 64.0f }, 1 );
				gate_t ours                    = gate( "orange portal 1", gate_kind_t::portal, 3, -1, { 500.0f, -4.0f, 0.0f }, 2 );
				floor.m_portal = ours.m_portal = 1;
				wall.m_portal                  = 2;
				demo.m_gates                   = { ours, floor, gate( "speed", gate_kind_t::sprayer, 10, 30, { 500.0f, 0.0f, 400.0f } ), wall, gate( "bounce", gate_kind_t::sprayer, 20, -1, { 500.0f, 0.0f, 400.0f } ) };
				build_links( demo, nullptr, &io, nullptr, &track );
				const link_t* link = find_link( demo, link_kind_t::gel, link_side_t::wait );
				ok                 = expect_true( link && std::strcmp( link->m_source.m_name, "speed" ) == 0 && std::strcmp( link->m_gates[ 0 ].m_name, "blue portal 1" ) == 0 &&
				                                      std::strcmp( link->m_gates[ 1 ].m_name, "blue portal 2" ) == 0 && link->m_made == 12 && link->m_lag == link->m_block - 12,
				                                  "a speed run waits on its sprayer and the runner's pair its stream went through" ) &&
				     ok;
				// the floor portal off the stream: the sprayer alone.
				demo.m_gates[ 1 ].m_position = { 700.0f, 0.0f, 0.0f };
				build_links( demo, nullptr, &io, nullptr, &track );
				link = find_link( demo, link_kind_t::gel, link_side_t::wait );
				ok   = expect_true( link && std::strcmp( link->m_source.m_name, "speed" ) == 0 && !link->m_gates[ 0 ].m_name[ 0 ] && link->m_made == 10,
				                    "a stream through no portal of the runner's waits on the sprayer alone" ) &&
				     ok;
			}

			// the partner's own press of the sprayer's unnamed button at 108, as
			// Vault Entrance's blue (#1521): before it, a portal wait on blue's
			// floor portal alone, the stream's first. placed after the block
			// (#1531), the runner on its recorded path at the block minus half of
			// what the stream outlasted the pair (160 - 112) frees it too; a
			// sprayer that never stops needs no wait.
			{
				replay_demo_t        demo = partner_demo( );
				demos::robot_track_t track, runner = runner_track( );
				walk( demo, 0, 139, { }, { } );
				walk( demo, 140, 170, { 0.0f, 0.0f, 0.0f }, { 200.0f, 0.0f, 0.0f } );
				walk( runner, 0, 170, { 800.0f, 0.0f, 0.0f }, { 600.0f, 0.0f, 0.0f } );
				track.m_grounds = { { 0, 0 } };
				demos::map_io_t io;
				add_entity( io, "info_paint_sprayer", "speed", { 500.0f, 0.0f, 400.0f } );
				io.m_entities.back( ).m_values = { { "angles", "90 0 0" }, { "PaintType", "2" } };
				add_entity( io, "prop_under_button", "", { 100.0f, 0.0f, 0.0f }, { { "OnPressed", "speed", "Start" } } );
				gate_t floor   = gate( "blue portal 1", gate_kind_t::portal, 105, -1, { 500.0f, 4.0f, 0.0f }, 1 );
				gate_t wall    = gate( "blue portal 2", gate_kind_t::portal, 112, -1, { -200.0f, 0.0f, 64.0f }, 1 );
				floor.m_portal = 1;
				wall.m_portal  = 2;
				demo.m_gates   = { floor, gate( "speed", gate_kind_t::sprayer, 110, 160, { 500.0f, 0.0f, 400.0f } ), wall };
				demo.m_outcomes.push_back( outcome( 108, outcome_kind_t::use, "", 7, { 100.0f, 0.0f, 0.0f } ) );
				build_links( demo, nullptr, &io, &runner, &track );
				const link_t* before = find_link( demo, link_kind_t::portal, link_side_t::wait );
				ok                   = expect_true( before && before->m_used == 108 && std::strcmp( before->m_gates[ 0 ].m_name, "blue portal 1" ) == 0 &&
				                                        !before->m_gates[ 1 ].m_name[ 0 ] && before->m_made == 105 && before->m_block >= 0 && before->m_block < 108 &&
				                                        before->m_reach < 0.0f,
				                                    "the partner's press of the sprayer's button waits on the runner's first portal of the stream" ) &&
				     ok;
				demo.m_gates[ 0 ].m_open = 109;
				build_links( demo, nullptr, &io, &runner, &track );
				before                     = find_link( demo, link_kind_t::portal, link_side_t::wait );
				const std::int32_t at      = before ? before->m_block - 24 : 0;
				const float        on_path = 800.0f - 200.0f * static_cast< float >( at ) / 170.0f;
				ok                         = expect_true( before && before->m_made == 109 && before->m_reach == path_reach && std::fabs( before->m_place.m_x - on_path ) < 1.0f,
				                                          "a portal placed after the block: the runner that far on its path frees it too" ) &&
				     ok;
				demo.m_gates[ 1 ].m_close = -1;
				build_links( demo, nullptr, &io, &runner, &track );
				ok = expect_true( !find_link( demo, link_kind_t::portal, link_side_t::wait ), "a sprayer that never stops needs no wait before its press" ) && ok;
			}
			return ok;
		}

		// every world record board demo in P2SR_TEST_DEMOS: no gel move in a
		// map without an info_paint_sprayer, and the gel moves of the gel
		// chambers found (docs/recorded-partner-plan.md, kind 11).
		bool test_gel_world_records( ) {
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			const std::string game   = os::environment_variable( "P2SR_TEST_GAME" );
			std::error_code   error;
			if( folder.empty( ) || game.empty( ) || !std::filesystem::is_directory( folder, error ) ) {
				std::printf( "    gel world records: skipped (no P2SR_TEST_DEMOS demos or P2SR_TEST_GAME)\n" );
				return true;
			}
			struct wanted_t {
				const char*  m_id;
				std::int32_t m_power;
				std::int32_t m_count;
			};
			constexpr wanted_t wanted[]{
			    { "139238", bounce_gel, 1 },  // Bridge Gels: a bounce off blue gel
			    { "144628", speed_gel, 3 },   // Propulsion Crushers
			    { "151101", speed_gel, 1 },   // Propulsion Retrieval
			    { "175094", speed_gel, 1 },   // Vault Entrance
			    { "175095", speed_gel, 1 },
			};
			bool ok   = true;
			int  read = 0, sprayed = 0;
			for( const auto& entry : std::filesystem::directory_iterator( folder, error ) ) {
				const std::string name = entry.path( ).filename( ).string( );
				if( name.rfind( "board_", 0 ) != 0 || entry.path( ).extension( ) != ".dem" )
					continue;
				std::string          bytes;
				replay_demo_t        demo;
				demos::robot_track_t track;
				demos::map_io_t      io;
				if( !read_file( entry.path( ).string( ), bytes, 64u << 20 ) )
					continue;
				const robot_t robot = demos::recorded_robot( bytes_of( bytes ), bytes.size( ) );
				if( !read_replay( bytes_of( bytes ), bytes.size( ), robot == robot_t::orange ? 1 : 0, 0, demo ) ||
				    !demos::read_robot_track( bytes_of( bytes ), bytes.size( ), robot, track ) || !demos::read_map_io( demos::map_file( game, demo.m_map ), io ) )
					continue;
				++read;
				const bool sprayer = std::any_of( io.m_entities.begin( ), io.m_entities.end( ), []( const demos::map_io_entity_t& entity ) {
					return entity.m_class_name == "info_paint_sprayer";
				} );
				sprayed += sprayer ? 1 : 0;
				std::vector< gel_move_t > moves;
				gel_moves( demo.m_moments, track, io, demo.m_run_start, moves );
				const std::string id = name.substr( 6, name.size( ) - 10 );
				if( !sprayer && !moves.empty( ) ) {
					std::printf( "    gel world records: %s (%s) has %zu gel moves without gel, the first at %d\n", name.c_str( ), demo.m_map, moves.size( ), moves[ 0 ].m_tick );
					ok = false;
				}
				for( const wanted_t& one : wanted ) {
					if( id != one.m_id )
						continue;
					const auto found = std::count_if( moves.begin( ), moves.end( ), [ & ]( const gel_move_t& move ) {
						return move.m_power == one.m_power;
					} );
					if( found != one.m_count || static_cast< std::int32_t >( moves.size( ) ) != one.m_count ) {
						std::printf( "    gel world records: %s (%s) has %zu gel moves, wanted %d\n", name.c_str( ), demo.m_map, moves.size( ), one.m_count );
						ok = false;
					}
				}
			}
			std::printf( "    gel world records: %d demos read, %d in maps with gel\n", read, sprayed );
			return ok;
		}

		// AT7, every board demo in P2SR_TEST_DEMOS with its run's other demo
		// when it is there (the next or previous id, same map): each hold
		// stands before it ends what it holds (b < e, the limit is at most e),
		// and is free no later than the recording had it (lag <= b - k).
		bool test_hold_world_records( ) {
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			if( folder.empty( ) || os::environment_variable( "P2SR_TEST_GAME" ).empty( ) ) {
				std::printf( "    hold world records: skipped (no P2SR_TEST_DEMOS demos or P2SR_TEST_GAME)\n" );
				return true;
			}
			const auto map_of = [ & ]( const std::string& id ) {
				std::string          bytes;
				demos::demo_header_t header{ };
				return read_file( folder + "/board_" + id + ".dem", bytes, 64u << 20 ) && demos::parse_header( bytes_of( bytes ), bytes.size( ), header ) ? std::string( header.m_map )
				                                                                                                                                          : std::string( );
			};
			bool            ok = true;
			int             read{ }, holds{ };
			std::error_code error;
			for( const auto& entry : std::filesystem::directory_iterator( folder, error ) ) {
				const std::string name = entry.path( ).filename( ).string( );
				if( name.rfind( "board_", 0 ) != 0 || entry.path( ).extension( ) != ".dem" )
					continue;
				const std::string id  = name.substr( 6, name.size( ) - 10 );
				const std::string map = map_of( id );
				std::string       other;
				for( const long long near : { std::atoll( id.c_str( ) ) + 1, std::atoll( id.c_str( ) ) - 1 } ) {
					if( other.empty( ) && !map.empty( ) && map_of( std::to_string( near ) ) == map )
						other = std::to_string( near );
				}
				replay_demo_t        demo;
				demos::robot_track_t runner, partner;
				demos::map_io_t      io;
				board_links( id.c_str( ), other.c_str( ), demo, runner, partner, io );
				read += demo.m_links.empty( ) ? 0 : 1;
				for( const link_t& link : demo.m_links ) {
					if( link.m_side != link_side_t::hold )
						continue;
					++holds;
					if( link.m_block < link.m_used || link.m_block >= link.m_end || link.m_lag < 0 || link.m_lag > link.m_block - link.m_used ) {
						std::printf( "    hold world records: %s (%s) %s hold k %d e %d b %d lag %d\n", name.c_str( ), demo.m_map, link_kind_name( link.m_kind ), link.m_used, link.m_end,
						             link.m_block, link.m_lag );
						ok = false;
					}
				}
			}
			std::printf( "    hold world records: %d holds in %d demos with links\n", holds, read );
			return ok;
		}

		constexpr test_t tests[]{
		    { "partner links grounded", test_grounded },
		    { "partner links block tick", test_block_tick },
		    { "partner links portals", test_portal_links },
		    { "partner links carriers", test_carrier_links },
		    { "partner links gate wait", test_gate_wait },
		    { "partner links gate hold and ready", test_gate_hold_and_ready },
		    { "partner links join", test_join },
		    { "partner links press", test_press },
		    { "partner links press same name", test_press_same_name },
		    { "partner links gate shot", test_gate_shot },
		    { "partner links object", test_object },
		    { "partner links contact", test_contact },
		    { "partner links gate values", test_gate_values },
		    { "partner links world records", test_world_records },
		    { "partner links gel", test_gel },
		    { "partner links gel world records", test_gel_world_records },
		    { "partner links hold world records", test_hold_world_records },
		};
	}

	// partner link tests go here, in this file only.
	test_table_t partner_links_tests( ) noexcept {
		return make_table( tests );
	}
}
