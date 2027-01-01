#include "demo_files/demo_entities.h"
#include "demo_files/demo_gates.h"
#include "demo_files/demo_presses.h"
#include "partner_gates_support.h"
#include "recorded_partner/falls.h"
#include "recorded_partner/press_ticks.h"
#include "recorded_partner/replay.h"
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
#include <string>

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
		using recorded_partner::body_item_kind_t;
		using recorded_partner::body_item_t;
		using recorded_partner::body_verdict_t;
		using recorded_partner::clock_save_t;
		using recorded_partner::follow_t;
		using recorded_partner::laser_think_ticks;
		using recorded_partner::link_state_t;
		using recorded_partner::outcome_late;
		using recorded_partner::strikes_on_held;

		std::size_t allocations( ) noexcept {
			return g_allocations.load( );
		}

		// a runner on the recording's time: the track is the old run tick on every server tick, the link free before
		// it gets there, freed partway through its loitering (630 to 650) and that loitering played, not skipped.
		bool test_clock_on_time( ) {
			// a door the recording's partner loiters before, already open.
			link_t door   = link_at( link_kind_t::gate );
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
			link_t door = link_at( link_kind_t::gate );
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

			// the door opens and it goes after its lag, with the first tick's command.
			rig.m_value = 1;
			rig.follow( 1151, 1156 );
			const bool lagging = rig.m_replay.track( ) == 650.0 && rig.command( 1157 ).m_angles.m_y == 51.0f;
			rig.follow( 1157, 1157 );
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
			again.follow( 1155, 1160 );
			const bool over = reset && again.m_replay.track( ) == 650.0;
			again.follow( 1161, 1161 );

			const bool after = over && again.m_replay.track( ) == 651.0;
			if( !( stands && lagging && goes && after ) )
				std::printf(
				    "    clock unfree: stands %d (full %d still %d %.2f) lagging %d goes %d after %d (%d %.2f)\n",
				    stands, full, still, rig.m_replay.track( ), lagging, goes, after, reset, again.m_replay.track( ) );

			return stands && lagging && goes && after;
		}

		// a link with a lag is watched from its p, and one whose check holds and is old
		// enough by the time the track gets there doesn't slow it.
		bool test_clock_aging( ) {
			// a door open, and a cube out of its dropper, since 610.
			link_t door   = link_at( link_kind_t::gate );
			link_t cube   = link_at( link_kind_t::object );
			bool   passed = true;
			copy_text( cube.m_target, sizeof( cube.m_target ), "cube" );

			for( link_t link : { door, cube } ) {
				link.m_made = 610;
				link.m_lag  = 40;
				hold_rig_t rig( linked_run( { link } ) );
				door_world( rig, 1 );
				rig.m_entities[ 6 ].m_class = "prop_weighted_cube";
				rig.m_entities[ 6 ].m_name  = "cube";
				rig.m_replay.start( 1000 );

				// it is old enough and never waited for.
				const bool on = on_time( rig, 1000, 1060 ) && rig.m_replay.link_states( )[ 0 ].m_free &&
				                rig.m_replay.waited( ) == 0;

				if( !on )
					std::printf( "    clock aging, %s: %.2f since %d\n", recorded_partner::link_kind_name( link.m_kind ),
					             rig.m_replay.track( ), rig.m_replay.link_states( )[ 0 ].m_since );

				passed = passed && on;
			}

			return passed;
		}

		// a walk with a jump at 650, in the air to 679, its shot at 655.
		replay_demo_t jumping_run( ) {
			replay_demo_t demo = walking_run( );
			demo.m_on_ground.assign( 700, true );

			for( std::size_t tick = 651; tick < 680; ++tick )
				demo.m_on_ground[ tick ] = false;

			demo.m_flights.push_back( { 650, 680, 0, 0 } );

			for( demos::demo_usercmd_t& command : demo.m_commands )
				command.m_command.m_buttons = command.m_tick == 655 ? sdk::IN_ATTACK : 0u;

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
				        made.m_buttons == sdk::IN_DUCK && made.m_angles.m_y == 60.0f;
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

			bool passed = true;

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
					passed = false;
				}
			}

			return passed;
		}

		// a takeover starts again while it is down: in step with the run it has no body to ask, so it stays there until
		// the savestate comes.
		bool test_clock_fell_in_step( ) {
			// released, with nothing in its way any more.
			const auto rig          = released( );
			rig->m_loose.m_position = { 62.0f, 5.0f, 0.0f };

			// in step before it could take its jump up again.
			rig->m_replay.keep_in_step( true );
			rig->follow( 1061, 1065 );
			const bool down = rig->m_replay.fell( ) == body_reason_t::bridge && rig->m_replay.track( ) == 660.0;

			// by itself again, it does so.
			rig->m_replay.keep_in_step( false );
			rig->follow( 1066, 1066 );
			const bool up = rig->m_replay.fell( ) == body_reason_t::none && rig->m_replay.track( ) > 660.0;

			if( !( down && up ) )
				std::printf( "    clock fell in step: down %d up %d, track %.2f\n", down, up, rig->m_replay.track( ) );

			return down && up;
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

		// the runner's bridge comes under its feet as it stands (Bridge Repulsion), however late: until then it stays on
		// the floor it has, though they are where the run's was.
		bool steps_onto_late( ) {
			replay_demo_t demo = walking_run( );
			demo.m_on_ground.assign( 700, true );
			body_item_t bridge{ };
			bridge.m_kind          = body_item_kind_t::floor;
			bridge.m_tick          = 680;
			bridge.m_until         = 699;
			bridge.m_verdict       = recorded_partner::body_verdict_t::trusted;
			bridge.m_trusted_until = 680;
			demo.m_items           = { bridge };

			for( std::int32_t tick = 600; tick < 700; ++tick )
				demo.m_runner_moments.push_back( { tick, { 500.0f, 0.0f, 0.0f }, { }, false } );

			hold_rig_t rig( demo );
			rig.m_runner.m_known    = true;
			rig.m_runner.m_grounded = true;
			rig.m_runner.m_position = { 500.0f, 0.0f, 0.0f };
			rig.m_replay.start( 1000 );
			// the step onto it is asked for a tick ahead.
			rig.follow( 1000, 1078 );
			rig.m_floor = false;
			rig.follow( 1079, 1160 );
			const double stood = rig.m_replay.track( );
			const bool   waits = rig.m_replay.fell( ) == body_reason_t::none && stood == 679.0;
			rig.m_floor        = true;
			rig.follow( 1161, 1171 );

			if( waits && rig.m_replay.fell( ) == body_reason_t::none && rig.m_replay.track( ) > 680.0 )
				return true;

			std::printf( "    clock steps onto a late bridge: stood at %.2f, then %.2f, %s\n", stood,
			             rig.m_replay.track( ), body_reason_name( rig.m_replay.fell( ) ) );

			return false;
		}

		// what it stands on goes away, also while a link holds it there: it falls
		// at once, and for good.
		bool test_clock_floor_goes( ) {
			// a link holding it on a bridge.
			replay_demo_t demo = linked_run( { link_at( link_kind_t::gate ) } );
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

			return stays && steps_onto_late( );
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
			                    rig->m_replay.stand( ) == body_reason_t::bridge && made.m_buttons == sdk::IN_DUCK &&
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

			const bool passed = off > 0.0f && further > off && loaded > off && loaded < further && started == 0.0f && never;
			if( !passed )
				std::printf( "    clock aside: %.2f, on %.2f, loaded %.2f, started %.2f, exact %d\n",
				             static_cast< double >( off ), static_cast< double >( further ),
				             static_cast< double >( loaded ), static_cast< double >( started ), never );

			return passed;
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
			link_t door   = link_at( link_kind_t::gate );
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

		// a rig standing at this link, the door shut.
		std::unique_ptr< hold_rig_t > rig_at_link( const link_t& link ) {
			auto rig = std::make_unique< hold_rig_t >( linked_run( { link } ) );
			door_world( *rig, 0 );

			return rig;
		}

		// a part undone isn't one, so the partner still stands; then a part stays.
		bool undone_part_holds( hold_rig_t& rig ) {
			rig.m_replay.heard( "manager", "SetStateATrue", "", 1100 );
			rig.m_replay.heard( "manager", "SetStateAFalse", "", 1100 );
			rig.m_replay.heard( "manager", "SetValue", "1", 1100 );
			rig.m_replay.heard( "manager", "SetValue", "0", 1100 );
			rig.follow( 1151, 1151 );
			const bool holds = rig.m_replay.track( ) == 650.0;
			rig.m_replay.heard( "manager", "SetStateATrue", "", 1152 );

			return holds;
		}

		void bring_cube( hold_rig_t& rig, const vector_t& place ) {
			rig.m_entities[ 7 ].m_class    = "prop_weighted_cube";
			rig.m_entities[ 7 ].m_position = place;
		}

		// a group's press is heard from its parts.
		bool press_heard_goes( ) {
			link_t group       = link_at( link_kind_t::press );
			group.m_gates[ 0 ] = named( "", gate_kind_t::door );
			copy_text( group.m_target, "manager" );
			auto heard = rig_at_link( group );
			bool part  = true;

			const auto free = [ & ] { part = undone_part_holds( *heard ); };
			const bool goes = stands_then_goes( *heard, free, "press heard" );

			return goes && part;
		}

		// late, it sees what is thrown to it before its own track has the throw, and takes its loitering back.
		bool late_for_a_throw( ) {
			link_t thrown   = link_at( link_kind_t::object );
			thrown.m_place  = { 300.0f, 0.0f, 0.0f };
			thrown.m_near   = recorded_partner::match_reach;
			thrown.m_let_go = true;
			thrown.m_loiter = 605;

			const auto late = rig_at_link( thrown );
			late->m_replay.hold( 610, 50 );
			late->m_replay.start( 1000 );
			late->follow( 1000, 1060 );
			const bool behind = late->m_replay.track( ) == 610.0;

			// it flies by, and is gone before the partner's own track comes to it.
			bring_cube( *late, thrown.m_place );
			late->follow( 1061, 1062 );
			bring_cube( *late, { 300.0f, 0.0f, -900.0f } );
			late->follow( 1063, 1065 );

			const double track = late->m_replay.track( );
			if( !behind || track < 651.0 )
				std::printf( "    clock late for a throw: behind %d, track %.1f\n", behind, track );

			return behind && track >= 651.0;
		}

		// presses (the runner's part heard, or the partner first) and objects: each stands, then goes.
		bool test_clock_link_kinds( ) {
			const vector_t place{ 300.0f, 0.0f, 0.0f };

			bool all = press_heard_goes( );

			// a press the partner gets to before the runner's part.
			link_t first        = link_at( link_kind_t::press );
			first.m_place       = place;
			first.m_reach       = 10.0f;
			auto       pressed  = rig_at_link( first );
			const auto to_press = [ & ] { pressed->m_runner.m_position = { 320.0f, 0.0f, 0.0f }; };
			all                 = stands_then_goes( *pressed, to_press, "press, the partner first" ) && all;

			// an object brought to its place.
			link_t object      = link_at( link_kind_t::object );
			object.m_place     = place;
			object.m_near      = recorded_partner::match_reach;
			auto       brought = rig_at_link( object );
			const auto bring   = [ & ] { bring_cube( *brought, place ); };
			all                = stands_then_goes( *brought, bring, "object" ) && all;

			// one the run's runner had let go of isn't there while ours still holds it.
			object.m_let_go = true;
			auto held       = rig_at_link( object );
			bring_cube( *held, place );
			held->set( 2, "m_hAttachedObject", 7 );
			const auto let_go = [ & ] { held->set( 2, "m_hAttachedObject", -1 ); };
			all               = stands_then_goes( *held, let_go, "object in their hands" ) && all;

			return late_for_a_throw( ) && all;
		}

		// a savestate saved standing puts the track and links back; start clears them.
		bool test_clock_savestates( ) {
			// saved standing at a shut door.
			hold_rig_t saved( linked_run( { link_at( link_kind_t::gate ) } ) );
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

		// beside a takeover it is Exact until the player has the controls; then it goes by its own timing.
		bool test_clock_in_step( ) {
			// a door the runner had open by 610, shut in our game, and one still to come.
			link_t past   = link_at( link_kind_t::gate );
			past.m_made   = 610;
			link_t coming = past;
			coming.m_made = 640;

			for( const link_t& door : { past, coming } ) {
				hold_rig_t rig( linked_run( { door } ) );
				door_world( rig, 0 );
				rig.m_replay.keep_in_step( true );
				rig.m_replay.start( 1000 );

				// in step it is on the recording's time.
				if( !on_time( rig, 1000, 1020 ) || !rig.m_replay.exact( ) )
					return false;

				// then what the runner did by then is done, and what is to come is waited for.
				rig.m_replay.keep_in_step( false );
				rig.follow( 1021, 1080 );

				const double track = door.m_made == 610 ? 680.0 : 650.0;

				if( rig.m_replay.exact( ) || rig.m_replay.track( ) != track )
					return false;
			}

			return true;
		}

		// Exact: the track plays one tick a tick whatever the links and the runner do, no link's state touched, no
		// loitering skipped, signals at their ticks; its last command played as recorded, then it ends. the choice
		// takes effect at the next start.
		bool test_clock_exact( ) {
			// a shut door, which Exact ignores.
			link_t door   = link_at( link_kind_t::gate );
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
			const bool  passed  = read && strikes.size( ) >= 2 && strikes[ 0 ].m_tick == 1007 &&
			                    strikes[ 1 ].m_tick == 1010 &&
			                    std::all_of( strikes.begin( ), strikes.end( ), []( const demos::laser_strike_t& strike ) {
				                    return std::strcmp( strike.m_name, "turretLaser_laser_2" ) == 0;
			                    } );

			if( !passed ) {
				std::printf( "    world record laser strikes: read %d, %zu on what orange held\n", read ? 1 : 0,
				             strikes.size( ) );

				for( const demos::laser_strike_t& strike : strikes )
					std::printf( "      %d %s %.1f %.1f %.1f\n", strike.m_tick, strike.m_name,
					             static_cast< double >( strike.m_end.m_x ), static_cast< double >( strike.m_end.m_y ),
					             static_cast< double >( strike.m_end.m_z ) );
			}

			return passed;
		}

		// a strike on what the run held comes on our laser's think as on the run's: whatever
		// our laser's phase, the track plays 679 just before one, at most 2 ticks later.
		bool test_clock_laser_phase( ) {
			bool passed = true;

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
					passed = false;
				}
			}

			return passed;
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
			bool passed = rig->m_replay.start( 1000 ) && on_time( *rig, 1000, 1049 );

			// blocked at 650.
			game.m_block( *rig );
			rig->follow( 1050, 1150 );
			passed = passed && rig->m_replay.track( ) == 650.0 && rig->m_replay.stand( ) == reason &&
			         rig->m_replay.stood( ) > 90 && rig->command( 1151 ).m_forward == 0.0f;

			// free again at our 1151.
			game.m_free( *rig );
			rig->follow( 1151, 1151 );
			passed = passed && rig->m_replay.stand( ) == body_reason_t::none && rig->command( 1152 ).m_forward == 1.0f;
			rig->follow( 1152, 1152 );
			passed = passed && rig->m_replay.track( ) > 650.0;

			if( !passed )
				std::printf( "    clock body: %s fails (%s, track %.2f)\n", body_reason_name( reason ),
				             body_reason_name( rig->m_replay.stand( ) ), rig->m_replay.track( ) );

			return passed;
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
			door.m_gates.push_back( link_at( link_kind_t::gate ).m_gates[ 0 ] );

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
			return ( rig.command( tick ).m_buttons & sdk::IN_ATTACK ) != 0;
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
				command.m_command.m_buttons = command.m_tick == shot ? sdk::IN_ATTACK : 0u;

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

		// a track tick's command is given once: when the second step of two run in one frame fails after our game ran
		// both, its shot isn't fired again as the partner goes on; a loaded clock fires it again. a step that was free
		// as its command was given is taken.
		bool test_clock_command_once( ) {
			bool passed = true;

			for( const std::int32_t frame : { 1, 2 } )
				passed = command_once( frame ) && passed;

			// its own shot on that tick may move its pair before the step is played
			// (Bridge Gels).
			const bool goes = track_without_pair( 1054 ) == 660.0 && track_without_pair( 1053 ) == 654.0;

			if( !goes )
				std::printf( "    clock command once: with its pair gone %.2f, before %.2f\n",
				             track_without_pair( 1054 ), track_without_pair( 1053 ) );

			return passed && goes;
		}

		// nothing on the per tick path allocates: 1000 ticks standing at a link and
		// two ties, read in our game.
		bool test_clock_no_allocation( ) {
			// standing at a link and two ties.
			replay_demo_t demo =
			    tied_run( { tie_at( thing_kind_t::funnel, 650, 610 ), tie_at( thing_kind_t::bridge, 650, 610 ) } );
			demo.m_links = { link_at( link_kind_t::gate ) };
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

		// nor looking whether the player needs another try, here on for good: they wait before a pair that is there.
		bool test_clock_uses_no_allocation( ) {
			replay_demo_t demo = tied_run( { tie_at( thing_kind_t::portals, 650, 610 ) } );

			for( std::int32_t tick = 600; tick < 700; ++tick )
				demo.m_runner_moments.push_back( { tick, { 300.0f, static_cast< float >( tick ), 0.0f }, { }, false } );

			recorded_partner::find_uses( demo, { demo.m_ties[ 0 ].m_touch }, std::vector< bool >( 700, true ) );
			hold_rig_t rig( demo );
			portal_world( rig, { }, { }, true );
			rig.m_runner.m_position = { 300.0f, 605.0f, 0.0f };
			rig.m_runner.m_grounded = true;
			rig.m_replay.set_recovers( true );
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1150 );

			const std::size_t before = allocations( );
			rig.follow( 1151, 2150 );
			const std::size_t made = allocations( ) - before;

			if( made != 0 || rig.m_replay.track( ) != 650.0 )
				std::printf( "    clock uses no allocation: %zu allocations, track %.2f\n", made, rig.m_replay.track( ) );

			return made == 0 && rig.m_replay.track( ) == 650.0;
		}

		// nor does playing a part of the run a second time, on the tick it goes back or after it.
		bool test_clock_back_no_allocation( ) {
			hold_rig_t rig( linked_run( { link_at( link_kind_t::gate, 690 ) } ) );
			door_world( rig, 1 );
			rig.m_replay.set_recovers( true );
			rig.m_replay.start( 1000 );
			rig.follow( 1000, 1080 );

			const std::size_t before = allocations( );
			const bool        back   = rig.m_replay.go_back( 610 );
			player_command_t  command{ };

			for( std::int32_t tick = 1081; tick <= 1140; ++tick ) {
				rig.follow( tick, tick );
				rig.m_source( rig.m_source_context, tick + 1, command );
			}

			const std::size_t made   = allocations( ) - before;
			const bool        passed = back && made == 0 && rig.m_replay.track( ) == 669.0;

			if( !passed )
				std::printf( "    clock back no allocation: back %d, %zu allocations, track %.2f\n", back, made,
				             rig.m_replay.track( ) );

			return passed;
		}

		// nor does a partner that fell: lying there, on its way back, and playing on.
		bool test_clock_fall_no_allocation( ) {
			const auto rig          = released( );
			rig->m_loose.m_position = { 60.0f, 0.0f, -900.0f };
			rig->m_loose.m_grounded = true;
			rig->m_replay.set_recovers( true );
			const std::size_t before = allocations( );
			player_command_t  command{ };

			for( std::int32_t tick = 1061; tick <= 1150; ++tick ) {
				rig->follow( tick, tick );
				rig->m_source( rig->m_source_context, tick + 1, command );
			}

			const std::size_t made = allocations( ) - before;

			if( made != 0 || rig->m_replay.track( ) <= 660.0 )
				std::printf( "    clock fall no allocation: %zu allocations, track %.2f\n", made, rig->m_replay.track( ) );

			return made == 0 && rig->m_replay.track( ) > 660.0;
		}

		constexpr test_t tests[]{
		    { "partner clock back no allocation", test_clock_back_no_allocation },
		    { "partner clock on time", test_clock_on_time },
		    { "partner clock unfree link", test_clock_unfree },
		    { "partner clock aging link", test_clock_aging },
		    { "partner clock falls", test_clock_falls },
		    { "partner clock brush", test_clock_brush },
		    { "partner clock fell in step", test_clock_fell_in_step },
		    { "partner clock landing", test_clock_landing },
		    { "partner clock not off yet", test_clock_not_off_yet },
		    { "partner clock floor goes", test_clock_floor_goes },
		    { "partner clock fell savestate", test_clock_fell_savestate },
		    { "partner clock aside", test_clock_aside },
		    { "partner clock no damage", test_clock_no_damage },
		    { "partner clock free links", test_clock_free },
		    { "partner clock link kinds", test_clock_link_kinds },
		    { "partner clock savestates", test_clock_savestates },
		    { "partner clock in step", test_clock_in_step },
		    { "partner clock exact", test_clock_exact },
		    { "partner clock body", test_clock_body },
		    { "partner clock command once", test_clock_command_once },
		    { "partner clock no allocation", test_clock_no_allocation },
		    { "partner clock uses no allocation", test_clock_uses_no_allocation },
		    { "partner clock fall no allocation", test_clock_fall_no_allocation },
		    { "partner clock laser phase", test_clock_laser_phase },
		    { "partner gates world record laser strikes", test_world_record_laser_strikes },
		};
	}

	// partner clock tests go here, in this file only.
	const add_tests_t add{ tests };
}
