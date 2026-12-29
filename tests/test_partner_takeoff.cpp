// when the partner's body takes off, and how it takes its jump up again.

#include "demo_files/demo_robot_track.h"
#include "partner_body_test_support.h"
#include "recorded_partner/partner_body.h"
#include "tests.h"
#include "text.h"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace p2sr::tests {
	namespace {
		using recorded_partner::body_item_t;
		using recorded_partner::flight_blocked;
		using recorded_partner::floor_there;
		using recorded_partner::grounded;
		using recorded_partner::in_time;
		using recorded_partner::jump_reach;
		using recorded_partner::outcome_kind_t;
		using recorded_partner::partner_outcome_t;
		using recorded_partner::ready_reach;
		using recorded_partner::runner_place;
		using recorded_partner::takes_up;

		// the run's one flight, with the runner this far from where the run's was.
		body_reason_t takeoff( const body_run_t& run, body_game_t& game, float away = 0.0f ) {
			body_world_t world = game.world( );

			if( !run.m_runner.m_moments.empty( ) )
				world.m_runner.m_position = run.m_runner.m_moments[ 0 ].m_position;

			world.m_runner.m_position.m_x += away;
			return flight_blocked( run.m_demo, run.m_demo.m_flights[ 0 ], world );
		}

		// leaves the game nothing of what a jump could need, and the body in a door. it is
		// changed in place: a returned copy's door entities would point into the original.
		void empty_game( body_game_t& game ) {
			game.m_floor = game.m_pair = game.m_carrier = game.m_gate = false;
			game.m_inside                                             = door_entity;
		}

		// a plate its moving part has yet to bring: on its way as long as the
		// run's was, it will be there; else the runner has to be in place.
		bool takeoff_waits_for_plate( ) {
			body_game_t none;
			empty_game( none );

			body_game_t moving = none;
			moving.m_gate      = true;
			moving.m_gate_age  = 6;

			const body_run_t before = jump_onto_plate( 15 ), after = jump_onto_plate( 25 );
			if( takeoff( before, none ) != body_reason_t::floor || takeoff( before, moving ) != body_reason_t::none ||
			    takeoff( after, none, 0.0f ) != body_reason_t::none ||
			    takeoff( after, none, 1000.0f ) != body_reason_t::ready ||
			    takeoff( after, moving, 1000.0f ) != body_reason_t::none )
				return false;

			// one tick less on its way is not enough.
			moving.m_gate_age = 5;

			return takeoff( before, moving ) == body_reason_t::floor;
		}

		// a floor the recording says nothing about: while it isn't there, it is the runner's to bring.
		bool takeoff_waits_for_floor( ) {
			body_run_t run;
			run.jump( 88 );
			run.runner_at( 0, { 500.0f, 0.0f, 0.0f } );
			run.build( );
			body_game_t all, none;
			empty_game( none );

			if( takeoff( run, none, 1000.0f ) != body_reason_t::ready || takeoff( run, none, 0.0f ) != body_reason_t::none ||
			    takeoff( run, all, 1000.0f ) != body_reason_t::none )
				return false;

			// not one it may bring itself, by a press or a shot in the air.
			for( const outcome_kind_t kind : { outcome_kind_t::press, outcome_kind_t::portal } ) {
				partner_outcome_t own{ };
				own.m_kind            = kind;
				own.m_tick            = 30;
				run.m_demo.m_outcomes = { own };
				run.build( );

				if( takeoff( run, none, 1000.0f ) != body_reason_t::none )
					return false;
			}

			// theirs again, when they placed a portal after that.
			run.gate( "theirs", gate_kind_t::portal, 35, -1, { }, 1 );
			run.build( );

			return takeoff( run, none, 1000.0f ) == body_reason_t::ready;
		}

		// each kind's own reason.
		bool takeoff_reasons_by_kind( ) {
			body_game_t all, none;
			empty_game( none );

			body_run_t door;
			door.jump( );
			door.door( { 118.0f, 0.0f, 40.0f }, 1, 15, 60 );
			door.build( );
			body_run_t funnel;
			funnel.jump( );
			funnel.m_demo.m_carriers.push_back( { 25, 35, partner_entity, demos::carrier_kind_t::funnel, 60, 61, -1 } );
			funnel.build( );

			return takeoff( door, all ) == body_reason_t::none && takeoff( door, none ) == body_reason_t::door &&
			       takeoff( funnel, none ) == body_reason_t::funnel &&
			       takeoff( jump_onto( 70, 15 ), none ) == body_reason_t::floor;
		}

		// where the run's runner is around tick 25: on the way, at its place, and past it.
		float placing_x( std::int32_t tick ) {
			if( tick < 24 )
				return 500.0f;

			return tick < 27 ? 1000.0f : 1500.0f;
		}

		bool test_takeoff( ) {
			// what was there at the run's takeoff has to be there.
			body_game_t all, none;
			empty_game( none );

			const body_run_t required = jump_through( 1, 15 ), trusted = jump_through( 1, 25 );
			if( takeoff( required, all ) != body_reason_t::none || takeoff( required, none ) != body_reason_t::portals )
				return false;

			// in place, or not: at most ready_reach from the run's runner.
			if( takeoff( trusted, none, ready_reach ) != body_reason_t::none ||
			    takeoff( trusted, none, ready_reach + 1.0f ) != body_reason_t::ready ||
			    takeoff( trusted, all, 1000.0f ) != body_reason_t::none )
				return false;

			// a portal of its own placed after the takeoff asks for nothing.
			if( takeoff( jump_through( 2, 25 ), none, 1000.0f ) != body_reason_t::none )
				return false;

			// or where the run's runner placed it from, up to that tick (25, which
			// their moment of 26 shows).
			body_run_t runs = jump_through( 1, 25 );
			for( demos::track_moment_t& moment : runs.m_demo.m_runner_moments )
				moment.m_position.m_x = placing_x( moment.m_tick );

			if( takeoff( runs, none, 500.0f ) != body_reason_t::none ||
			    takeoff( runs, none, 1000.0f ) != body_reason_t::ready ||
			    takeoff( runs, none, 0.0f ) != body_reason_t::none )
				return false;

			// the plate.
			if( !takeoff_waits_for_plate( ) || !takeoff_waits_for_floor( ) )
				return false;

			// a trip 6 ticks after they placed the pair, and a plate 19 after it was set going, which it needs all of to
			// come: they are less than 4 behind.
			for( body_run_t made : { runs, jump_onto_plate( 21 ) } ) {
				for( demos::track_moment_t& moment : made.m_demo.m_runner_moments )
					moment.m_position.m_x = 500.0f + 20.0f * static_cast< float >( moment.m_tick );

				if( takeoff( made, none, 20.0f * 18.0f ) != body_reason_t::none ||
				    takeoff( made, none, 20.0f * 17.0f ) != body_reason_t::ready )
					return false;
			}

			return takeoff_reasons_by_kind( );
		}

		// the run's one flight with the runner at x, for the first time or again.
		body_reason_t takeoff_at( const body_run_t& run, body_game_t& game, float x, bool again ) {
			body_world_t world        = game.world( );
			world.m_runner.m_position = { x, 0.0f, 0.0f };
			world.m_again             = again;

			return flight_blocked( run.m_demo, run.m_demo.m_flights[ 0 ], world );
		}

		// a second time, one who is past where they made it is told what is missing, not to get in place. in the first time,
		// or on their way there, it is where they are.
		bool test_takeoff_again( ) {
			body_game_t none;
			empty_game( none );
			body_run_t run = jump_through( 1, 25 );

			for( demos::track_moment_t& moment : run.m_demo.m_runner_moments )
				moment.m_position.m_x = moment.m_tick < 10 ? 0.0f : placing_x( moment.m_tick );

			return takeoff_at( run, none, 1500.0f, true ) == body_reason_t::portals &&
			       takeoff_at( run, none, 1500.0f, false ) == body_reason_t::ready &&
			       takeoff_at( run, none, 0.0f, true ) == body_reason_t::ready &&
			       takeoff_at( run, none, 3000.0f, true ) == body_reason_t::ready &&
			       takeoff_at( run, none, 1000.0f, true ) == body_reason_t::none;
		}

		// a step's verdict with the runner away from x 500, this many commands behind the run.
		body_reason_t step_behind( const body_run_t& run, body_game_t& game, std::int32_t tick, float away,
		                           std::int32_t behind, bool trusts = true ) {
			body_world_t world        = game.world( );
			world.m_runner.m_position = { 500.0f + away, 0.0f, 0.0f };
			world.m_behind            = behind;
			world.m_trusts            = trusts;

			return step_blocked( run.m_demo, tick, world );
		}

		// onto a bridge out of a portal the runner shoots only as it lands (Bridge
		// Fling): with them in place it steps there a command before our game has it,
		// no further, and not to get back on its track. a portal has to be there.
		bool test_step_onto_later( ) {
			body_game_t none;
			none.m_floor = none.m_pair = none.m_carrier = false;

			const auto at = [ & ]( const body_run_t& run, std::int32_t tick, float away, std::int32_t behind,
			                       bool trusts = true ) {
				return step_behind( run, none, tick, away, behind, trusts );
			};

			// a bridge and a pair that come as it lands on or goes into them.
			const body_run_t onto = jump_onto( 70, 40 ), through = jump_through( 1, 30 );

			const bool passed =
			    at( onto, 39, 0.0f, 0 ) == body_reason_t::none && at( onto, 40, 0.0f, 0 ) == body_reason_t::floor &&
			    at( onto, 40, 0.0f, 1 ) == body_reason_t::none && at( onto, 40, 1000.0f, 1 ) == body_reason_t::floor &&
			    at( onto, 40, 0.0f, 1, false ) == body_reason_t::floor &&
			    at( onto, 41, 0.0f, 1 ) == body_reason_t::floor && at( through, 31, 0.0f, 2 ) == body_reason_t::portals;
			if( !passed )
				std::printf( "    onto later: %d %d %d, through %d\n", static_cast< int >( at( onto, 40, 0.0f, 0 ) ),
				             static_cast< int >( at( onto, 40, 0.0f, 1 ) ),
				             static_cast< int >( at( onto, 41, 0.0f, 1 ) ),
				             static_cast< int >( at( through, 31, 0.0f, 2 ) ) );

			return passed;
		}

		// a jump through a pair of the runner's and, once they moved one of it at 25,
		// through that.
		body_run_t moved_jump( ) {
			// the pair that was there from 22 to 25 gets an item before the later one.
			body_run_t run = jump_through( 1, 25 );
			run.gate( "one", gate_kind_t::portal, 22, 25, { }, 1 );
			body_item_t before = run.m_demo.m_items[ run.m_demo.m_flights[ 0 ].m_first_item ];
			before.m_tick = before.m_until = 23;
			before.m_trusted_until         = 22;
			before.m_gates[ 0 ] = before.m_gates[ 1 ] = static_cast< std::int32_t >( run.m_demo.m_gates.size( ) ) - 1;
			run.m_demo.m_items.insert( run.m_demo.m_items.begin( ), before );
			++run.m_demo.m_flights[ 0 ].m_item_count;

			return run;
		}

		// the flight's verdict with the runner standing at x.
		body_reason_t jump_from( const body_run_t& run, body_game_t& game, float x ) {
			body_world_t world        = game.world( );
			world.m_runner.m_position = { x, 0.0f, 0.0f };

			return flight_blocked( run.m_demo, run.m_demo.m_flights[ 0 ], world );
		}

		// it goes through a pair first that the runner made for this jump and moves in
		// it: with that one there it jumps, wherever they shoot from (Vertical Flings).
		bool test_takeoff_moved( ) {
			const body_run_t run = moved_jump( );
			body_game_t      game;
			const auto       jumps = [ & ]( float x ) { return jump_from( run, game, x ); };

			// without a pair they have to stand where they shot from; with the first one, anywhere.
			game.m_pair       = false;
			const bool none   = jumps( 500.0f ) == body_reason_t::none && jumps( 2000.0f ) == body_reason_t::ready;
			game.m_pair       = true;
			game.m_pair_until = 25;

			return none && jumps( 2000.0f ) == body_reason_t::none;
		}

		// whether a runner at a place, going 600, is in time for the run's way from 40 to 60.
		bool ready_at( const std::vector< demos::track_moment_t >& moments, const vector_t& place ) {
			player_state_t runner{ };
			runner.m_position = place;
			runner.m_velocity = { 600.0f, 0.0f, 0.0f };
			runner.m_grounded = runner.m_known = true;

			return in_time( moments, 40, 60, 3, runner );
		}

		// the run's runner goes 400 along x until 40 and then half of it back, 50 beside.
		bool test_in_time( ) {
			// the run's way out and back.
			std::vector< demos::track_moment_t > moments;

			for( std::int32_t tick = 0; tick <= 61; ++tick )
				moments.push_back( { tick,
				                     { tick <= 41 ? static_cast< float >( tick - 1 ) * 10.0f
				                                  : static_cast< float >( 81 - tick ) * 10.0f,
				                       tick <= 41 ? 0.0f : 50.0f, 0.0f },
				                     { },
				                     false } );

			const auto ready = [ & ]( const vector_t& place ) { return ready_at( moments, place ); };

			// at its end, less than 3 behind, or 3; on the way out beside the end.
			return ready( { 200.0f, 50.0f, 0.0f } ) && ready( { 380.0f, 0.0f, 0.0f } ) &&
			       !ready( { 370.0f, 0.0f, 0.0f } ) && !ready( { 220.0f, 0.0f, 0.0f } );
		}

		// whether it jumps without the pair there, with the runner passing a place at a speed.
		bool jumps_on_the_way( const body_run_t& run, float x, float y, float speed ) {
			body_game_t game;
			game.m_pair                   = false;
			body_world_t world            = game.world( );
			world.m_runner.m_position     = { x, y, 0.0f };
			world.m_runner.m_velocity.m_x = speed;

			return flight_blocked( run.m_demo, run.m_demo.m_flights[ 0 ], world ) == body_reason_t::none;
		}

		// before a jump to what the runner makes: they come by near its place long
		// before the run's was there, as that one did.
		bool test_takeoff_on_the_way( ) {
			// the run's runner walks to x 650 and waits there.
			body_run_t run = jump_through( 1, 25 );
			for( demos::track_moment_t& moment : run.m_demo.m_runner_moments )
				moment.m_position.m_x = 500.0f + 10.0f * static_cast< float >( std::min( moment.m_tick, 15 ) );

			const auto jumps = [ & ]( float x, float y, float speed ) { return jumps_on_the_way( run, x, y, speed ); };

			// a little short of where the run's waited is there; 90 short isn't, 90 beside it is.
			return jumps( 630.0f, 0.0f, 0.0f ) && !jumps( 560.0f, 0.0f, 0.0f ) && !jumps( 560.0f, 0.0f, 600.0f ) &&
			       jumps( 650.0f, 90.0f, 600.0f );
		}

		// whether it jumps with the runner in its way, standing or moving as given.
		bool jumps_past( const body_run_t& run, const player_state_t& runner, bool collide ) {
			body_game_t game;
			game.m_in_way             = runner_entity;
			body_world_t world        = game.world( );
			world.m_runner.m_position = runner.m_position;
			world.m_runner.m_velocity = runner.m_velocity;
			world.m_runner.m_grounded = runner.m_grounded;
			world.m_players_collide   = collide;

			return flight_blocked( run.m_demo, run.m_demo.m_flights[ 0 ], world ) == body_reason_t::none;
		}

		player_state_t runner_state( const vector_t& at, float speed, bool grounded ) {
			player_state_t runner{ };
			runner.m_position     = at;
			runner.m_velocity.m_x = speed;
			runner.m_grounded     = grounded;

			return runner;
		}

		// before a jump into the runner: only one who stands still, where the
		// run's runner didn't.
		bool test_takeoff_runner( ) {
			body_run_t run;
			run.jump( );
			run.runner_at( 0, { 500.0f, 0.0f, 0.0f } );
			run.build( );
			const vector_t on_path{ 130.0f, 0.0f, 0.0f };
			const auto     jumps = [ & ]( const vector_t& at, float speed, bool grounded, bool collide = true ) {
                return jumps_past( run, runner_state( at, speed, grounded ), collide );
			};

			// held by one standing on the path; not by one moving, in the air, passable or elsewhere.
			if( jumps( on_path, 0.0f, true ) || !jumps( on_path, 100.0f, true ) || !jumps( on_path, 0.0f, false ) ||
			    !jumps( on_path, 0.0f, true, false ) || !jumps( { 1000.0f, 0.0f, 0.0f }, 0.0f, true ) )
				return false;

			// the run's stood there too, and moved on in time.
			run.m_runner.m_moments.clear( );
			run.runner_at( 0, on_path );
			run.build( );

			return jumps( on_path, 0.0f, true );
		}

		// 1 it jumps, 0 the bridge holds it, -1 something else does. the run's bridge was up
		// until a tick, the runner is this late, and ours is in the way or not.
		int jump_past_bridge( body_run_t& run, std::int32_t until, std::int32_t late, bool up ) {
			run.m_demo.m_bridges = { { 5, until, 61, 70, { 152.0f, -64.0f, 50.0f }, { 160.0f, 64.0f, 51.0f } } };
			body_game_t game;
			game.m_in_way    = up ? bridge_entity : -1;
			body_world_t now = game.world( );
			now.m_runner     = { };
			runner_place( run.m_demo.m_runner_moments, 20 - late, now.m_runner.m_position );
			now.m_runner.m_velocity = { 0.0f, 240.0f, 0.0f };
			now.m_runner.m_grounded = now.m_runner.m_known = true;

			const body_reason_t reason = flight_blocked( run.m_demo, run.m_demo.m_flights[ 0 ], now );

			if( reason == body_reason_t::none )
				return 1;

			return reason == body_reason_t::bridge ? 0 : -1;
		}

		// a light bridge across the jump's way at 34, up in the run until a tick.
		bool test_takeoff_bridge( ) {
			body_run_t run;
			run.jump( );

			// the runner walks past, far from the jump.
			for( std::int32_t tick = 0; tick <= 60; ++tick )
				run.m_runner.m_moments.push_back(
				    { tick, { 500.0f, static_cast< float >( tick ) * 4.0f, 0.0f }, { }, false } );

			run.build( );
			const auto jumps = [ & ]( std::int32_t until, std::int32_t late, bool up = true ) {
				return jump_past_bridge( run, until, late, up );
			};

			// the runner ends it at 30: up to 3 ticks late they still do in time.
			if( jumps( 30, 0 ) != 1 || jumps( 30, 3 ) != 1 || jumps( 30, 4 ) != 0 || jumps( 30, 4, false ) != 1 )
				return false;

			// gone before the takeoff; still up in the run too; ended by the partner's own shot.
			if( jumps( 15, 0 ) != 0 || jumps( -1, 10 ) != 1 || jumps( 50, 10 ) != 1 )
				return false;

			// its own portal closing at 30 is what ended the bridge.
			run.gate( "own", gate_kind_t::portal, 5, 30, { }, 2 );
			return jumps( 30, 10 ) == 1;
		}

		// where the run's robots touched in the air, ours aren't in each other's way.
		bool test_touch( ) {
			body_run_t run;
			run.jump( );

			// the partner is 40 units before the runner at 30, a width and robots_touch.
			run.runner_at( 0, { 160.0f, 0.0f, 0.0f } );
			run.build( );
			body_game_t game;
			game.m_in_way = runner_entity;

			// from the touch to the landing the runner is not in the way.
			return step( run, 29, game ) == body_reason_t::runner && step( run, 30, game ) == body_reason_t::none &&
			       step( run, 39, game ) == body_reason_t::none && step( run, 40, game ) == body_reason_t::runner;
		}

		// ---- release ---------------------------------------------------------------------

		// what it stands on, up to its takeoff, which the steps don't ask for. and
		// one released in the air at 24 (walks 4 units a tick, 40 up) takes its jump up
		// again at the tick nearest to it, up to the one it would be at by now.
		bool test_floor_and_take_up( ) {
			// the bridge it lands on has to be there for it to stand at 45, not at 10.
			const body_run_t run = jump_onto( -1, -1 );
			body_game_t      game;

			if( !floor_there( run.m_demo, 45, game.world( ) ) )
				return false;

			game.m_floor = false;

			if( floor_there( run.m_demo, 45, game.world( ) ) || !floor_there( run.m_demo, 10, game.world( ) ) )
				return false;

			// leaving the bridge again, its takeoff asks for no floor.
			body_run_t off = jump_onto( -1, -1 );
			off.m_partner.m_grounds.push_back( { 50, -1 } );
			off.build( );

			const std::int32_t leaves = off.m_demo.m_flights.back( ).m_takeoff;
			if( leaves < 45 || floor_there( off.m_demo, leaves, game.world( ) ) ||
			    !floor_there( off.m_demo, leaves + 1, game.world( ) ) )
				return false;

			// the tick it takes the jump up at, by where it was released.
			game.m_floor  = true;
			const auto up = [ & ]( std::int32_t last, float x, float z = 40.0f, bool grounded = false ) {
				return takes_up( run.m_demo, 24, last, { { x, 0.0f, z }, grounded }, game.world( ) );
			};

			if( up( 24, 96.0f ) != 24 || up( 30, 112.0f ) != 28 || up( 26, 112.0f ) != 26 ||
			    up( 30, 96.0f, 40.0f - jump_reach ) != 24 || up( 30, 96.0f, 39.0f - jump_reach ) != -1 ||
			    takes_up( run.m_demo, 45, 45, { { 180.0f, 0.0f, 0.0f } }, game.world( ) ) != -1 )
				return false;

			// on the ground again it is on its landing at 40, as high as that, or nowhere.
			if( up( 45, 170.0f, 0.0f, true ) != 40 || up( 39, 170.0f, 0.0f, true ) != -1 ||
			    up( 45, 170.0f, -floor_under - 1.0f, true ) != -1 || up( 45, 112.0f, 40.0f, true ) != -1 )
				return false;

			// the runner or a bridge in the way, or the runner around it, and it can't.
			for( const std::int32_t entity : { runner_entity, bridge_entity } ) {
				game.m_in_way = entity;

				if( up( 30, 112.0f ) != -1 )
					return false;
			}

			game.m_in_way = -1;
			game.m_inside = runner_entity;

			return up( 30, 112.0f ) == -1;
		}

		// before a jump past a door: ours as the run's was, or not in the way. a rate of 0 is a shut door's too, and
		// says nothing; one still opening as the run's was lets it by though it is in the way. whether ours is as the
		// run's was (same) and in the way, over what the door's opening said.
		bool takeoff_by_door_state( ) {
			body_run_t door;
			door.jump( );
			door.door( { 118.0f, 0.0f, 40.0f }, 1, 15, 60 );
			door.build( );
			struct case_t {
				bool               m_same;
				std::int32_t       m_inside;
				std::int64_t       m_value;
				demos::gate_prop_t m_prop;
				body_reason_t      m_reason;
			};

			using prop_t = demos::gate_prop_t;
			for( const case_t& one : { case_t{ false, -1, 1, prop_t::sequence, body_reason_t::none },
			                           case_t{ false, door_entity, 1, prop_t::sequence, body_reason_t::door },
			                           case_t{ true, door_entity, 1, prop_t::sequence, body_reason_t::none },
			                           case_t{ true, door_entity, 1, prop_t::playback_rate, body_reason_t::none },
			                           case_t{ true, door_entity, 0, prop_t::playback_rate, body_reason_t::door },
			                           case_t{ true, -1, 0, prop_t::playback_rate, body_reason_t::none } } ) {
				demos::gate_change_t& state = door.m_demo.m_gate_changes[ 1 ];
				state.m_prop                = one.m_prop;
				state.m_value               = one.m_value;
				body_game_t  game;
				body_world_t world = game.world( );
				static bool  same;
				same              = one.m_same;
				game.m_inside     = one.m_inside;
				world.m_gate_open = []( void*, const demos::gate_change_t&, std::int32_t ) { return same; };

				if( flight_blocked( door.m_demo, door.m_demo.m_flights[ 0 ], world ) != one.m_reason )
					return false;
			}

			return true;
		}

		// a moving part it lands on must have come, though nothing is in the way.
		bool takeoff_needs_part( ) {
			body_run_t part;
			part.jump( 77 );
			part.gate( "stairs", gate_kind_t::mover, 15, -1, { 118.0f, 0.0f, 40.0f }, 0, 77 );
			demos::gate_change_t moves{ };
			moves.m_tick   = 15;
			moves.m_kind   = gate_kind_t::mover;
			moves.m_prop   = demos::gate_prop_t::movement;
			moves.m_value  = 1;
			moves.m_entity = 77;
			copy_text( moves.m_name, sizeof( moves.m_name ), "stairs" );
			part.m_demo.m_gate_changes.push_back( moves );
			part.build( );

			// held while it lands on the part, not when it lands on the world.
			body_game_t still;
			still.m_gate                           = false;
			const body_reason_t on_it              = takeoff( part, still );
			part.m_partner.m_grounds[ 2 ].m_entity = 0;
			part.build( );

			return on_it == body_reason_t::door && takeoff( part, still ) == body_reason_t::none;
		}

		// it stood on a floor that opened under it, and fell straight down: ours must have opened too (the old lifts at a
		// level's end open only once both players are in them).
		bool takeoff_needs_open_floor( ) {
			body_run_t lift;

			for( std::int32_t tick = 0; tick <= 60; ++tick ) {
				const float fallen = 3.0f * static_cast< float >( std::max( tick - 20, 0 ) );
				lift.m_demo.m_moments.push_back( { tick, { 0.0f, 0.0f, 640.0f - fallen }, { }, { }, 0u, 0u, tick } );
			}

			lift.m_partner.m_grounds.push_back( { 22, -1 } );
			lift.gate( "floor_rot", gate_kind_t::mover, 15, 33, { 0.0f, 40.0f, 640.0f }, 0, 77 );
			demos::gate_change_t moves{ };
			moves.m_kind   = gate_kind_t::mover;
			moves.m_prop   = demos::gate_prop_t::movement;
			moves.m_entity = 77;
			copy_text( moves.m_name, sizeof( moves.m_name ), "floor_rot" );

			for( const std::int32_t tick : { 15, 33 } ) {
				moves.m_tick  = tick;
				moves.m_value = tick == 15 ? 1 : 0;
				lift.m_demo.m_gate_changes.push_back( moves );
			}

			lift.build( );
			body_game_t shut;
			body_game_t open;
			shut.m_gate = false;

			return takeoff( lift, shut ) == body_reason_t::door && takeoff( lift, open ) == body_reason_t::none;
		}

		bool test_takeoff_door( ) {
			// each state of the door's animation.
			if( !takeoff_by_door_state( ) )
				return false;

			// a door that only began to open: the run's had been at it for 6 ticks as it
			// took its first step off the ground.
			body_run_t opening;
			opening.jump( );
			opening.door( { 118.0f, 0.0f, 40.0f }, 1, 15, 60 );
			opening.build( );

			for( const std::int32_t age : { 5, 6 } ) {
				body_game_t game;
				game.m_gate_age = age;
				game.m_inside   = door_entity;

				if( takeoff( opening, game ) != ( age < 6 ? body_reason_t::door : body_reason_t::none ) )
					return false;

				// every step after it asks for one tick more, as the door gets one older.
				for( std::int32_t tick = opening.m_demo.m_flights[ 0 ].m_takeoff + 1; age == 6 && tick < 30;
				     ++tick, ++game.m_gate_age ) {
					if( step( opening, tick, game ) != body_reason_t::none )
						return false;
				}
			}

			// a shut door is in the way on every step up to its middle, not on that one only.
			for( const float before : { 81.0f, 100.0f } ) {
				body_game_t shut;
				shut.m_gate   = false;
				shut.m_in_way = door_entity;
				shut.m_way_to = before;

				if( takeoff( opening, shut ) != body_reason_t::door )
					return false;
			}

			// one it only reaches after its middle, before it lands: also in the way. behind its landing it isn't.
			for( const float from : { 130.0f, 170.0f } ) {
				body_game_t beyond;
				beyond.m_gate     = false;
				beyond.m_in_way   = door_entity;
				beyond.m_way_from = from;

				if( takeoff( opening, beyond ) != ( from < 160.0f ? body_reason_t::door : body_reason_t::none ) )
					return false;
			}

			return takeoff_needs_part( ) && takeoff_needs_open_floor( );
		}

		constexpr test_t tests[]{
		    { "partner body takeoff", test_takeoff },
		    { "partner body takeoff again", test_takeoff_again },
		    { "partner body takeoff runner", test_takeoff_runner },
		    { "partner body takeoff bridge", test_takeoff_bridge },
		    { "partner body takeoff on the way", test_takeoff_on_the_way },
		    { "partner body in time", test_in_time },
		    { "partner body step onto later", test_step_onto_later },
		    { "partner body takeoff moved", test_takeoff_moved },
		    { "partner body touch", test_touch },
		    { "partner body floor and take up", test_floor_and_take_up },
		    { "partner body takeoff door", test_takeoff_door },
		};
	}

	// the partner's body tests go here, in this file only.
	test_table_t partner_takeoff_tests( ) noexcept {
		return make_table( tests );
	}
}
