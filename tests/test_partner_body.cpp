#include "demo_files/demo_robot_track.h"
#include "demo_files/map_io.h"
#include "files.h"
#include "partner_body_test_support.h"
#include "recorded_partner/partner_body.h"
#include "recorded_partner/partner_links.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "user_data.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

// the partner's body (docs/recorded_partner.md, "The partner's body"): the
// rules on tracks made here in a game made here, then the world record demos
// in the world they were recorded in.
namespace p2sr::tests {
	namespace {
		using recorded_partner::body_choice_t;
		using recorded_partner::body_half;
		using recorded_partner::body_item_kind_t;
		using recorded_partner::body_item_t;
		using recorded_partner::body_lift;
		using recorded_partner::body_step_t;
		using recorded_partner::body_top;
		using recorded_partner::body_top_ducked;
		using recorded_partner::body_verdict_t;
		using recorded_partner::build_links;
		using recorded_partner::due_tick;
		using recorded_partner::flight_blocked;
		using recorded_partner::flight_t;
		using recorded_partner::floor_there;
		using recorded_partner::in_time;
		using recorded_partner::mark_trips;
		using recorded_partner::next_step;
		using recorded_partner::outcome_kind_t;
		using recorded_partner::outcome_late;
		using recorded_partner::partner_outcome_t;
		using recorded_partner::read_replay;
		using recorded_partner::rests_at;
		using recorded_partner::runner_place;
		using recorded_partner::share_gates;
		using recorded_partner::share_timer;

		// the run has one flight with one item, and its verdict.
		bool verdict_is( const body_run_t& run, body_item_kind_t kind, body_verdict_t verdict ) {
			const replay_demo_t& demo = run.m_demo;

			const bool passed = demo.m_flights.size( ) == 1 && demo.m_flights[ 0 ].m_item_count == 1 &&
			                    demo.m_items[ demo.m_flights[ 0 ].m_first_item ].m_kind == kind &&
			                    demo.m_items[ demo.m_flights[ 0 ].m_first_item ].m_verdict == verdict;
			if( !passed )
				std::printf( "    verdict: wanted item %d with verdict %d, %zu flights, %zu items\n",
				             static_cast< int >( kind ), static_cast< int >( verdict ), demo.m_flights.size( ),
				             demo.m_items.size( ) );

			return passed;
		}

		// ---- steps -----------------------------------------------------------------------

		// on foot through a pair of owner's portals on the step to tick 11.
		body_run_t through_portals( std::int32_t owner ) {
			body_run_t run;
			run.walk( 20 );

			// after the trip the path is at the other portal.
			for( std::size_t index = 11; index < run.m_demo.m_moments.size( ); ++index )
				run.m_demo.m_moments[ index ].m_position.m_y = 2000.0f;

			run.gate( "one", gate_kind_t::portal, 5, -1, { 48.0f, 0.0f, 54.0f }, owner );
			run.gate( "two", gate_kind_t::portal, 5, -1, { 40.0f, 2000.0f, 54.0f }, owner );
			run.build( );

			return run;
		}

		bool test_step_portals( ) {
			// a step through a pair asks for that pair only, with the runner's portals or its own.
			for( const std::int32_t owner : { 1, 2 } ) {
				const body_run_t run = through_portals( owner );
				body_game_t      game;

				// with the pair there the step is free, and nothing is swept.
				if( step( run, 11, game ) != body_reason_t::none || game.m_owner != owner || game.m_sweeps != 0 )
					return false;

				// without it only the step through is blocked.
				game.m_pair = false;

				if( step( run, 11, game ) != body_reason_t::portals || step( run, 10, game ) != body_reason_t::none ||
				    step( run, 12, game ) != body_reason_t::none )
					return false;
			}

			// a jump the recording has no portals for isn't checked, or swept.
			body_run_t run = through_portals( 1 );
			run.m_demo.m_gates.clear( );
			run.build( );
			body_game_t game;
			game.m_pair = false;

			return step( run, 11, game ) == body_reason_t::none && game.m_sweeps == 0;
		}

		// the runner in the way of a step holds it, unless the robots don't block each other.
		bool runner_holds_step( const body_run_t& run, body_game_t& game ) {
			// also near a portal.
			game.m_in_way = runner_entity;

			for( const bool near : { true, false } ) {
				game.m_portal = near;

				if( step( run, 50, game ) != body_reason_t::runner )
					return false;
			}

			// robots that pass through each other.
			body_world_t apart_robots      = game.world( );
			apart_robots.m_players_collide = false;

			return step_blocked( run.m_demo, 50, apart_robots ) == body_reason_t::none;
		}

		// what the body is in already doesn't hold it, nor hides the rest.
		bool starting_inside_is_free( const body_run_t& run ) {
			for( const std::int32_t inside : { runner_entity, bridge_entity, door_entity } ) {
				body_game_t in;
				in.m_gate   = false;
				in.m_inside = inside;

				if( step( run, 50, in ) != body_reason_t::none )
					return false;
			}

			// in the door, with a bridge in the way.
			body_game_t leaf;
			leaf.m_gate   = false;
			leaf.m_inside = door_entity;
			leaf.m_in_way = bridge_entity;

			if( step( run, 50, leaf ) != body_reason_t::bridge )
				return false;

			// in one part of a door, with its other in the way.
			const std::int32_t parts[]{ door_entity, door_entity + 1 };
			leaf.m_door_entities = { parts, 2 };
			leaf.m_in_way        = door_entity + 1;

			return step( run, 50, leaf ) == body_reason_t::door;
		}

		// the door holds it only while the recording had it open and ours isn't as far.
		bool door_holds_step( const body_run_t& run, body_game_t& game ) {
			// shut before and after, it says nothing.
			game.m_in_way = door_entity;

			for( const std::int32_t tick : { 30, 50, 69 } ) {
				if( step( run, tick, game ) != body_reason_t::door )
					return false;
			}

			if( step( run, 29, game ) != body_reason_t::none || step( run, 70, game ) != body_reason_t::none )
				return false;

			// ours has been open for as long as the run's, 20 ticks at 50, but for two: its
			// panels may be a tick behind. not for as long: they are in the way.
			game.m_gate = true;

			for( const std::int32_t age : { 18, 17 } ) {
				game.m_gate_age = age;

				if( step( run, 50, game ) != ( age == 18 ? body_reason_t::none : body_reason_t::door ) )
					return false;
			}

			return true;
		}

		// a game in which the door's leaf stands across the partner's way: its face at an x, its edge at a y.
		struct leaf_game_t : body_game_t {
			float m_face{ 178.0f };
			float m_edge{ -100.0f };

			static bool meets_leaf( void* context, const vector_t& from, const vector_t& to, const vector_t&,
			                        const vector_t& maxs, const std::int32_t* only, std::size_t, std::int32_t,
			                        sweep_t& out ) {
				const auto& game  = static_cast< const leaf_game_t& >( *static_cast< body_game_t* >( context ) );
				const bool  door  = only && only[ 0 ] == door_entity && to.m_y + maxs.m_y > game.m_edge;
				out.m_start_solid = door && from.m_x + maxs.m_x > game.m_face;
				out.m_hit         = door && to.m_x + maxs.m_x > game.m_face;

				return true;
			}

			body_reason_t at( const body_run_t& run, std::int32_t tick ) {
				body_world_t around = world( );
				around.m_sweep      = meets_leaf;

				return step_blocked( run.m_demo, tick, around );
			}
		};

		// at a shut door it stops where a player would, and not in the leaf. its run went on through it.
		bool test_stops_at_door( ) {
			// at 4 units a tick past the door's middle on the step to 46. the door opened at 35.
			body_run_t walks;
			walks.walk( 100 );
			walks.door( { 182.0f, 0.0f, 20.0f }, 1, 35, 90 );
			body_run_t jumps = walks;
			walks.build( );

			// at 160 a player has 2 units left, at 164 they would be 2 in the leaf.
			leaf_game_t shut;
			shut.m_gate = false;

			if( shut.at( walks, 40 ) != body_reason_t::none || shut.at( walks, 41 ) != body_reason_t::door )
				return false;

			// ours opened three ticks after the run's, or two.
			leaf_game_t opens;

			for( const std::int32_t age : { 3, 4 } ) {
				opens.m_gate_age = age;

				if( opens.at( walks, 41 ) != ( age == 3 ? body_reason_t::door : body_reason_t::none ) )
					return false;
			}

			// an open leaf beside its way, which only the full width meets.
			leaf_game_t beside = shut;
			beside.m_edge      = 14.0f;

			for( std::int32_t tick = 38; tick <= 50; ++tick ) {
				if( beside.at( walks, tick ) != body_reason_t::none )
					return false;
			}

			// pressed against it in its run, a little in the leaf by the track's error.
			leaf_game_t pressed = shut;
			pressed.m_face      = 175.5f;

			if( pressed.at( walks, 41 ) != body_reason_t::door )
				return false;

			// in the air it meets the leaf at the same place, but can't wait for one that opens a few ticks later.
			jumps.m_partner.m_grounds.push_back( { 31, -1 } );
			jumps.m_partner.m_grounds.push_back( { 61, 0 } );
			jumps.build( );
			opens.m_gate_age = 2;

			return shut.at( jumps, 40 ) == body_reason_t::none && shut.at( jumps, 41 ) == body_reason_t::door &&
			       opens.at( jumps, 41 ) == body_reason_t::none && opens.at( walks, 41 ) == body_reason_t::door;
		}

		bool test_step_way( ) {
			// past a door in the middle of its open state, from 30 to 70: at 50.
			body_run_t run;
			run.walk( 100 );
			run.door( { 198.0f, 0.0f, 20.0f }, 1, 30, 70 );
			run.build( );

			// nothing in the way: the step is free, swept with the body's hulls, at the door with the player's too, and
			// without a floor check.
			body_game_t game;
			game.m_gate = false;

			if( step( run, 50, game ) != body_reason_t::none || game.m_sweeps != 3 || game.m_floors != 0 ||
			    game.m_mins.m_x != -hull_half || game.m_mins.m_z != body_lift || game.m_maxs.m_y != hull_half ||
			    game.m_maxs.m_z != body_top || game.m_runner_mins.m_x != -body_half || game.m_runner_mins.m_z != 0.0f )
				return false;

			// the runner in the way, and what the body starts in.
			if( !runner_holds_step( run, game ) || !starting_inside_is_free( run ) )
				return false;

			// a bridge in the way.
			game.m_in_way = bridge_entity;

			if( step( run, 50, game ) != body_reason_t::bridge )
				return false;

			// the door in the way.
			if( !door_holds_step( run, game ) )
				return false;

			// partly in a portal, no door or bridge is swept.
			const int sweeps = game.m_sweeps;
			game.m_portal    = true;

			if( step( run, 50, game ) != body_reason_t::none || game.m_sweeps != sweeps )
				return false;

			// where the run's runner ducked, the body swept is the ducked one.
			run.m_demo.m_runner_states = { { 0, 0.0f, true, true } };
			game.m_portal              = false;

			return step( run, 50, game ) == body_reason_t::door && game.m_maxs.m_z == body_top_ducked;
		}

		// a sweep that hits the runner only where it goes past x 100.
		bool sweep_runner_ahead( void*, const vector_t&, const vector_t& to, const vector_t&, const vector_t&,
		                         const std::int32_t* only, std::size_t, std::int32_t, sweep_t& out ) {
			out       = { };
			out.m_hit = only && *only == runner_entity && to.m_x > 100.0f;

			return true;
		}

		// the runner at a portal's exit, and under the partner: only where the
		// run's landed on them does the body end over its feet.
		bool test_step_runner( ) {
			// at the portal's exit the runner holds the step through, swept where the body comes out.
			const body_run_t trip = through_portals( 1 );
			body_game_t      exit;
			exit.m_inside = runner_entity;

			if( step( trip, 11, exit ) != body_reason_t::runner || exit.m_runner_moved != 0.0f ||
			    step( trip, 12, exit ) != body_reason_t::none )
				return false;

			// one ahead of it in the air, touching it at 25, moves on in the same tick;
			// one who comes at it from farther away isn't in its step.
			body_run_t flies;
			flies.jump( );
			flies.build( );
			struct flight_case_t {
				float         m_speed;
				std::int32_t  m_tick;
				body_reason_t m_reason;
			};

			for( const flight_case_t& one :
			     { flight_case_t{ 0.0f, 26, body_reason_t::runner }, flight_case_t{ 240.0f, 26, body_reason_t::none },
			       flight_case_t{ -960.0f, 24, body_reason_t::none } } ) {
				body_game_t  game;
				body_world_t world        = game.world( );
				world.m_runner.m_velocity = { one.m_speed, 0.0f, 0.0f };
				world.m_sweep             = sweep_runner_ahead;

				if( step_blocked( flies.m_demo, one.m_tick, world ) != one.m_reason )
					return false;
			}

			// where the run's partner landed on the runner, the landing step is swept from over its feet.
			body_run_t under;
			under.jump( runner_entity );
			under.build( );
			body_game_t game;

			for( const std::int32_t tick : { 39, 40 } ) {
				if( step( under, tick, game ) != body_reason_t::none ||
				    game.m_runner_mins.m_z != ( tick == 40 ? body_lift : 0.0f ) )
					return false;
			}

			return true;
		}

		// the change that let the partner by, not a later one it was already
		// in the door for (opening 1202, open idle 1310, past it at 1312), also
		// when it stood at the shut door until then.
		bool test_door_state( ) {
			// walking straight on, or standing 30 ticks at the shut door first.
			for( const std::int32_t waits : { 0, 30 } ) {
				body_run_t run;
				run.walk( 40 );

				// it waits at x 160, then walks on.
				for( std::int32_t tick = 41; tick <= 40 + waits; ++tick )
					run.m_demo.m_moments.push_back( { tick, { 160.0f, 0.0f, 0.0f }, { }, { }, 0u, 0u, tick } );

				for( std::int32_t tick = 41 + waits; tick <= 80 + waits; ++tick )
					run.m_demo.m_moments.push_back(
					    { tick, { 4.0f * static_cast< float >( tick - waits ), 0.0f, 0.0f }, { }, { }, 0u, 0u, tick } );

				// its middle is passed on the step to 46, 16 units after 42.
				run.door( { 182.0f, 0.0f, 20.0f }, 1, 35 + waits, 45 + waits );
				run.build( );

				// the gate item is at the step past the door, with the opening as its state.
				const auto item =
				    std::find_if( run.m_demo.m_items.begin( ), run.m_demo.m_items.end( ),
				                  []( const body_item_t& one ) { return one.m_kind == body_item_kind_t::gate; } );
				if( item == run.m_demo.m_items.end( ) || item->m_tick != 46 + waits ||
				    run.m_demo.m_gate_changes[ static_cast< std::size_t >( item->m_state ) ].m_tick != 35 + waits )
					return false;
			}

			return true;
		}

		// two end doors of one name, one behind the other: each is gone past at its own middle, also where the run ends
		// between them (Flings).
		bool test_two_doors_of_a_name( ) {
			for( const std::int32_t last : { 60, 100 } ) {
				body_run_t run;
				run.walk( last );

				// at 4 units a tick past the first on the step to 46, the second on the one to 76. both opened at 35.
				const float places[]{ 182.0f, 302.0f };

				for( const float place : places ) {
					demos::gate_change_t change{ };
					change.m_tick     = 35;
					change.m_kind     = gate_kind_t::door;
					change.m_prop     = demos::gate_prop_t::playback_rate;
					change.m_value    = 1;
					change.m_entity   = static_cast< std::int32_t >( place );
					change.m_position = { place, 0.0f, 20.0f };
					copy_text( change.m_name, sizeof( change.m_name ), "@exit_door" );
					run.m_demo.m_gate_changes.push_back( change );
				}

				run.m_demo.m_gates = demos::gates_from( run.m_demo.m_gate_changes );
				run.build( );

				std::vector< std::int32_t > passes;

				for( const body_item_t& item : run.m_demo.m_items ) {
					if( item.m_kind == body_item_kind_t::gate )
						passes.push_back( item.m_tick );
				}

				const std::vector< std::int32_t > expected =
				    last == 60 ? std::vector< std::int32_t >{ 46 } : std::vector< std::int32_t >{ 46, 76 };

				if( passes != expected )
					return false;
			}

			return true;
		}

		// on a bridge (or the runner) from 10, on the world again from 20, or up to a packet earlier.
		bool floor_is_checked_on( std::int32_t under ) {
			body_run_t run;
			run.walk( 30 );
			run.m_partner.m_grounds.push_back( { 11, under } );
			run.m_partner.m_grounds.push_back( { 21, 0 } );
			run.build( );
			body_game_t game;
			game.m_floor = false;

			// on the world no floor is looked for.
			if( step( run, 9, game ) != body_reason_t::none || step( run, 20, game ) != body_reason_t::none ||
			    game.m_floors != 0 )
				return false;

			// on the other it has to be there.
			if( step( run, 10, game ) != body_reason_t::floor || step( run, 15, game ) != body_reason_t::floor ||
			    step( run, 16, game ) != body_reason_t::none || game.m_floors != 2 )
				return false;

			game.m_floor = true;

			if( step( run, 15, game ) != body_reason_t::none )
				return false;

			// on the edge of a button's base (Bridge Catch): a hull wider than
			// the player's starts in its column, the narrow one is beside it.
			game.m_floor_solid  = hull_half + 1.0f;
			game.m_floor_missed = body_half;

			if( step( run, 15, game ) != body_reason_t::none )
				return false;

			game.m_floor = false;

			return step( run, 15, game ) == body_reason_t::floor;
		}

		// one it lands on at 40 may come max_step ticks late and lie a step lower, a
		// bridge not; one out of a portal is there when that portal is.
		bool floor_may_come_late( std::int32_t source ) {
			const bool bridge = source != -2;
			body_run_t run;
			run.jump( bridge_entity );

			if( bridge )
				run.m_demo.m_carriers.push_back(
				    { 30, 60, partner_entity, demos::carrier_kind_t::bridge, -1, -1, source } );

			run.build( );
			body_game_t game;
			game.m_floor = false;

			return step( run, 43, game ) == ( source == -1 ? body_reason_t::floor : body_reason_t::none ) &&
			       step( run, 44, game ) == ( source == 5 ? body_reason_t::none : body_reason_t::floor ) &&
			       game.m_floor_depth == floor_over + ( bridge ? floor_under : floor_over );
		}

		// a bridge out of a portal it shot as it lands may come as late as that shot's does; one the runner shot not.
		bool own_bridge_may_come_late( std::int32_t owner ) {
			body_run_t run;
			run.jump( bridge_entity );
			run.gate( "shot", gate_kind_t::portal, 40, -1, { 160.0f, 0.0f, 0.0f }, owner, 7 );
			run.m_demo.m_carriers.push_back( { 41, 90, partner_entity, demos::carrier_kind_t::bridge, -1, -1, 7 } );
			run.runner_at( 0, { 500.0f, 0.0f, 0.0f } );
			run.build( );

			body_game_t game;
			game.m_floor   = false;
			game.m_carrier = false;

			const bool own = owner == partner_entity;

			return step( run, 40, game ) == ( own ? body_reason_t::none : body_reason_t::floor ) &&
			       step( run, 50, game ) == body_reason_t::floor;
		}

		// it steps onto a moving part at 21, 15 over the floor, that takes it up or down from there. the packet of 20 is
		// missing, so its path is halfway up by then.
		body_run_t step_onto_part( float rise ) {
			body_run_t run;
			run.walk( 30 );

			for( std::size_t tick = 21; tick <= 30; ++tick )
				run.m_demo.m_moments[ tick ].m_position.m_z = 15.0f + rise * static_cast< float >( tick - 21 );

			run.m_demo.m_moments.erase( run.m_demo.m_moments.begin( ) + 20 );
			run.m_partner.m_grounds.push_back( { 22, 77 } );
			run.gate( "crusher", gate_kind_t::mover, 5, 40, { 500.0f, 0.0f, 0.0f }, 0, 77 );

			demos::gate_change_t moves{ };
			moves.m_tick   = 5;
			moves.m_kind   = gate_kind_t::mover;
			moves.m_prop   = demos::gate_prop_t::movement;
			moves.m_value  = 1;
			moves.m_entity = 77;
			copy_text( moves.m_name, sizeof( moves.m_name ), "crusher" );
			run.m_demo.m_gate_changes.push_back( moves );
			run.build( );

			return run;
		}

		// where the top of our part is as it steps onto it.
		float g_part_top{ };

		bool sweep_part( void*, const vector_t& from, const vector_t&, const vector_t& mins, const vector_t&,
		                 const std::int32_t* only, std::size_t, std::int32_t, sweep_t& out ) {
			// there is a floor, and nothing but the part is in the way.
			out.m_start_solid = only && only[ 0 ] == door_entity && from.m_z + mins.m_z < g_part_top;
			out.m_hit         = !only || out.m_start_solid;

			return true;
		}

		body_reason_t onto_part( const body_run_t& run, float top ) {
			body_game_t  game;
			body_world_t world = game.world( );
			world.m_sweep      = sweep_part;
			g_part_top         = top;

			return step_blocked( run.m_demo, 21, world );
		}

		// one that comes down to it has to be low enough to step onto, or it is put into its side and crushed (Rat Maze's
		// crusher, with a player a few ticks late). one that goes up would only get further away.
		bool test_part_comes_down( ) {
			const body_run_t down = step_onto_part( -2.5f );
			const body_run_t up   = step_onto_part( 2.5f );

			return onto_part( down, 23.0f ) == body_reason_t::door && onto_part( down, 18.0f ) == body_reason_t::none &&
			       onto_part( up, 23.0f ) == body_reason_t::none;
		}

		// one that takes it up is looked for under the place it leaves, one that
		// takes it down under the next (Propulsion Retrieval's plates at 884).
		bool floor_moves_with( float rise ) {
			body_run_t run;
			run.walk( 30 );
			run.m_partner.m_grounds.push_back( { 11, bridge_entity } );

			for( demos::demo_moment_t& moment : run.m_demo.m_moments )
				moment.m_position.m_z = rise * static_cast< float >( moment.m_tick );

			run.build( );
			body_game_t game;
			game.m_floor_rise = std::max( rise, 0.0f );

			return step( run, 15, game ) == body_reason_t::none;
		}

		// in a portal it stands on what is at the pair's other end: the floor
		// is there when ours is under it, or the pair is.
		bool floor_is_through_portal( ) {
			body_run_t run;
			run.walk( 30 );
			run.m_partner.m_grounds.push_back( { 11, bridge_entity } );
			run.gate( "one", gate_kind_t::portal, 5, -1, run.m_demo.m_moments[ 12 ].m_position, 1 );
			run.gate( "two", gate_kind_t::portal, 5, -1, { 0.0f, 5000.0f, 0.0f }, 1 );
			run.m_demo.m_gates[ 0 ].m_portal = 1;
			run.m_demo.m_gates[ 1 ].m_portal = 2;
			run.build( );
			body_game_t game;
			game.m_floor = false;

			if( step( run, 12, game ) != body_reason_t::none )
				return false;

			game.m_pair = false;
			return step( run, 12, game ) == body_reason_t::floor;
		}

		// the runner walks through where the bridge out of their portal will be: they aren't it. one from its projector
		// they only hide, and one it stood on them for is them.
		bool runner_is_no_bridge( std::int32_t source, bool on_runner ) {
			body_run_t run = jump_onto( source, 25 );

			for( body_item_t& item : run.m_demo.m_items )
				item.m_on_runner = on_runner;

			body_game_t game;
			game.m_floor_entity = runner_entity;
			game.m_floor_solid  = 0.0f;
			game.m_carrier      = false;

			return step( run, 50, game ) ==
			       ( source >= 0 && !on_runner ? body_reason_t::floor : body_reason_t::none );
		}

		// over the leaf of a door that lies in its doorway: there is the world's floor under it when ours lies elsewhere.
		bool door_leaf_is_no_floor( ) {
			constexpr std::int32_t leaf{ 270 };

			body_run_t run;
			run.walk( 30 );
			run.door( { 400.0f, 0.0f, 0.0f }, 1, 5, 25 );

			for( demos::gate_change_t& change : run.m_demo.m_gate_changes )
				change.m_entity = leaf;

			run.m_partner.m_grounds.push_back( { 11, leaf } );
			run.m_partner.m_grounds.push_back( { 21, 0 } );
			run.build( );
			body_game_t game;
			game.m_floor = false;

			return step( run, 15, game ) == body_reason_t::none && game.m_floors == 0;
		}

		bool test_step_floor( ) {
			if( !door_leaf_is_no_floor( ) )
				return false;

			// a bridge or the runner under it, between stretches on the world.
			for( const std::int32_t under : { bridge_entity, runner_entity } ) {
				if( !floor_is_checked_on( under ) )
					return false;
			}

			// a landing on a cube, a bridge, and a bridge out of a portal.
			for( const std::int32_t source : { -2, -1, 5 } ) {
				if( !floor_may_come_late( source ) )
					return false;
			}

			for( const std::int32_t owner : { partner_entity, runner_entity } ) {
				if( !own_bridge_may_come_late( owner ) )
					return false;
			}

			// a floor going up, and one going down.
			for( const float rise : { 12.0f, -12.0f } ) {
				if( !floor_moves_with( rise ) )
					return false;
			}

			return floor_is_through_portal( ) && runner_is_no_bridge( 70, false ) && runner_is_no_bridge( -1, false ) &&
			       runner_is_no_bridge( 70, true );
		}

		bool test_step_funnel( ) {
			// in a funnel from tick 10 to 20.
			body_run_t run;
			run.walk( 30 );
			run.m_demo.m_carriers.push_back( { 10, 20, partner_entity, demos::carrier_kind_t::funnel, 60, 61, -1 } );
			run.build( );
			body_game_t game;

			// with our funnel there the ride is free.
			if( step( run, 10, game ) != body_reason_t::none )
				return false;

			// without it only the steps in it are blocked.
			game.m_carrier = false;
			return step( run, 9, game ) == body_reason_t::none && step( run, 10, game ) == body_reason_t::funnel &&
			       step( run, 19, game ) == body_reason_t::funnel && step( run, 20, game ) == body_reason_t::none;
		}

		// Funnel Catch's blue: up a funnel to the ceiling it ends at, still there until its crouch takes it through
		// its own portal, whose other end it placed three ticks before. up a funnel to x 80, z 200 by 30, ducking from
		// 45 and through its own portal at 51.
		body_run_t funnel_rest_run( ) {
			body_run_t run;
			run.walk( 20 );

			for( std::int32_t tick = 21; tick <= 60; ++tick )
				run.m_demo.m_moments.push_back(
				    { tick,
				      { 80.0f, tick < 51 ? 0.0f : 2000.0f, 20.0f * static_cast< float >( std::min( tick - 20, 10 ) ) },
				      { },
				      { },
				      0u,
				      0u,
				      tick } );

			// in the air in a funnel from 22.
			run.m_partner.m_grounds.push_back( { 22, -1 } );
			run.m_partner.m_funnels.push_back( { 22, 60 } );
			run.m_demo.m_carriers.push_back( { 21, 50, partner_entity, demos::carrier_kind_t::funnel, 60, 61, -1 } );

			// its keys, and its track with the crouch.
			for( std::int32_t tick = 0; tick <= 60; ++tick ) {
				demos::demo_usercmd_t command{ };
				command.m_tick              = tick;
				command.m_command.m_buttons = tick < 45 ? 0u : sdk::IN_DUCK;
				run.m_demo.m_commands.push_back( command );
				run.m_partner.m_moments.push_back(
				    { tick, run.m_demo.m_moments[ static_cast< std::size_t >( tick ) ].m_position, { }, tick > 51 } );
			}

			// its portals: the one it goes into, and the one it places at 48.
			run.gate( "one", gate_kind_t::portal, 5, -1, { 80.0f, 0.0f, 254.0f }, 2 );
			run.gate( "two", gate_kind_t::portal, 48, -1, { 80.0f, 2000.0f, 254.0f }, 2 );

			for( const std::int32_t portal : { 1, 2 } ) {
				run.m_demo.m_gates[ static_cast< std::size_t >( portal - 1 ) ].m_portal = portal;
				partner_outcome_t placed{ };
				placed.m_kind   = outcome_kind_t::portal;
				placed.m_portal = portal;
				placed.m_tick   = portal == 1 ? 5 : 48;
				run.m_demo.m_outcomes.push_back( placed );
			}

			run.build( );
			return run;
		}

		// in a portal's hole nothing is under it, and no funnel holds it. it can wait there once it was still for a while, but
		// not in a level's tube, where there is no portal. a packet shows it a tick late.
		bool test_rest_hole( ) {
			body_run_t run;
			run.walk( 20 );

			for( std::int32_t tick = 21; tick <= 80; ++tick )
				run.m_demo.m_moments.push_back( { tick, { 80.0f, 0.0f, tick < 60 ? 16.0f : 200.0f }, { }, { }, 0u, 0u, tick } );

			for( std::int32_t tick = 0; tick <= 80; ++tick ) {
				demos::demo_usercmd_t command{ };
				command.m_tick = tick;
				run.m_demo.m_commands.push_back( command );
				run.m_partner.m_moments.push_back(
				    { tick, run.m_demo.m_moments[ static_cast< std::size_t >( tick ) ].m_position, { }, false } );
			}

			body_run_t tube = run;
			run.m_partner.m_grounds.push_back( { 22, -1 } );
			run.gate( "one", gate_kind_t::portal, 5, -1, { 80.0f, 0.0f, 72.0f }, 2 );

			// one that crouches there from 25 on: its packets don't show it, so it has to be over for sure.
			body_run_t crouched = run;

			for( std::size_t tick = 25; tick <= 80; ++tick )
				crouched.m_demo.m_commands[ tick ].m_command.m_buttons = sdk::IN_DUCK;

			run.build( );
			crouched.build( );
			tube.m_partner.m_grounds.push_back( { 22, -1 } );
			tube.build( );

			const bool rested = !rests_at( run.m_demo, 25 ) && rests_at( run.m_demo, 40 ) && rests_at( run.m_demo, 58 ) &&
			                    !rests_at( run.m_demo, 59 );
			const bool settled = !rests_at( crouched.m_demo, 40 ) && rests_at( crouched.m_demo, 58 );

			return rested && settled && !rests_at( tube.m_demo, 40 );
		}

		// the tick a portal is due, when its shot was made at made and missed.
		std::int32_t due_after_shot( partner_outcome_t shot, std::int32_t made ) {
			shot.m_shot = made;
			return due_tick( shot );
		}

		bool test_rest_funnel( ) {
			const body_run_t run = funnel_rest_run( );

			// it rests from when it is still to its crouch, and the rest is no flight.
			const std::vector< flight_t >& flights = run.m_demo.m_flights;
			const bool                     rested  = !rests_at( run.m_demo, 25 ) && rests_at( run.m_demo, 40 ) &&
			                    rests_at( run.m_demo, 44 ) && !rests_at( run.m_demo, 45 ) && flights.size( ) == 2 &&
			                    flights[ 0 ].m_takeoff == 20 && flights[ 1 ].m_takeoff == 44;

			// without the funnel it has nothing to rest in.
			body_game_t game;
			const bool  held = floor_there( run.m_demo, 40, game.world( ) );
			game.m_carrier   = false;
			const bool gone  = !floor_there( run.m_demo, 40, game.world( ) );

			// its portal is there for the step through it, however its shot went.
			partner_outcome_t shot    = run.m_demo.m_outcomes[ 1 ];
			const bool        in_time = shot.m_needed == 51 && due_tick( shot ) == 49;
			shot.m_needed             = 49;
			const bool its_tick       = due_tick( shot ) == 49;
			shot.m_needed             = 100;
			const bool late           = due_tick( shot ) == 48 + outcome_late;

			// its shot was made and missed: on the run's tick, or the one after a
			// shot that waited, never later than without it.
			const bool made = due_after_shot( shot, 47 ) == 48 && due_after_shot( shot, 45 ) == 48 &&
			                  due_after_shot( shot, 50 ) == 51 && due_after_shot( shot, 60 ) == 48 + outcome_late;

			// a floor button is pressed the tick after the run's.
			partner_outcome_t press{ };
			press.m_kind = outcome_kind_t::press;
			press.m_tick = 48;

			const bool button = due_tick( press ) == 49;

			// say which of these failed.
			if( !( rested && held && gone && in_time && its_tick && late && made && button ) )
				std::printf( "    rest: rested %d held %d gone %d in time %d its tick %d late %d made %d; %zu flights, "
				             "needed %d\n",
				             rested, held, gone, in_time, its_tick, late, made, flights.size( ),
				             run.m_demo.m_outcomes[ 1 ].m_needed );

			return rested && held && gone && in_time && its_tick && late && made && button;
		}

		// ---- flights ----------------------------------------------------------------------

		bool test_flights( ) {
			// a jump and a funnel ride out of it: one flight.
			body_run_t run;
			run.jump( );
			run.m_demo.m_carriers.push_back( { 25, 35, partner_entity, demos::carrier_kind_t::funnel, 60, 61, -1 } );
			run.build( );

			// from the jump to the landing, with a bit for every tick and the funnel as its item.
			const std::vector< flight_t >& flights = run.m_demo.m_flights;
			if( flights.size( ) != 1 || flights[ 0 ].m_takeoff != 20 || flights[ 0 ].m_landing != 40 ||
			    run.m_demo.m_on_ground.size( ) != 61 ||
			    !verdict_is( run, body_item_kind_t::funnel, body_verdict_t::required ) )
				return false;

			// up a slope, always on something: no flight.
			body_run_t slope;
			slope.walk( 60 );

			for( demos::demo_moment_t& moment : slope.m_demo.m_moments )
				moment.m_position.m_z = moment.m_position.m_x;

			slope.build( );

			if( !slope.m_demo.m_flights.empty( ) )
				return false;

			// a track that ends in the air has no landing, one that starts in it no takeoff.
			body_run_t ends;
			ends.walk( 30 );
			ends.m_partner.m_grounds = { { 0, -1 }, { 5, 0 }, { 26, -1 } };
			ends.build( );

			return ends.m_demo.m_flights.size( ) == 1 && ends.m_demo.m_flights[ 0 ].m_takeoff == 24 &&
			       ends.m_demo.m_flights[ 0 ].m_landing == -1;
		}

		// a jump onto the runner, there from a tick on and at away before it.
		body_run_t jump_onto_runner( float away, std::int32_t from ) {
			body_run_t run;
			run.jump( runner_entity );
			run.runner_at( 0, { 160.0f + away, 0.0f, -72.0f } );

			// from that tick on it is under the landing.
			for( demos::track_moment_t& moment : run.m_runner.m_moments ) {
				if( moment.m_tick >= from )
					moment.m_position.m_x = 160.0f;
			}

			run.build( );
			return run;
		}

		using kind_t    = body_item_kind_t;
		using verdict_t = body_verdict_t;

		// a trip or a bridge, by when it was made.
		bool verdicts_of_what_is_placed( ) {
			// placed before the takeoff (19) or after it; its own after it is its own business.
			if( !verdict_is( jump_through( 1, 15 ), kind_t::trip, verdict_t::required ) ||
			    !verdict_is( jump_through( 1, 25 ), kind_t::trip, verdict_t::trusted ) ||
			    !verdict_is( jump_through( 2, 15 ), kind_t::trip, verdict_t::required ) ||
			    !verdict_is( jump_through( 2, 25 ), kind_t::trip, verdict_t::ignored ) )
				return false;

			// a bridge out of the runner's portal, or straight from its projector.
			if( !verdict_is( jump_onto( 70, 15 ), kind_t::floor, verdict_t::required ) ||
			    !verdict_is( jump_onto( 70, 25 ), kind_t::floor, verdict_t::trusted ) ||
			    !verdict_is( jump_onto( -1, -1 ), kind_t::floor, verdict_t::required ) ||
			    !verdict_is( jump_onto( -1, 25 ), kind_t::floor, verdict_t::trusted ) )
				return false;

			// a guest's packets have it on the bridge some ticks later.
			body_run_t late                    = jump_onto( 70, 15 );
			late.m_demo.m_carriers[ 0 ].m_tick = 43;
			late.build( );

			return verdict_is( late, kind_t::floor, verdict_t::required );
		}

		// a floor that is no bridge.
		bool verdicts_of_other_floors( ) {
			// onto the runner, near where they were at the takeoff or far from it.
			if( !verdict_is( jump_onto_runner( 30.0f, 30 ), kind_t::floor, verdict_t::required ) ||
			    !verdict_is( jump_onto_runner( 200.0f, 30 ), kind_t::floor, verdict_t::trusted ) )
				return false;

			// onto a lift or a cube.
			body_run_t lift;
			lift.jump( 99 );
			lift.build( );

			if( !verdict_is( lift, kind_t::floor, verdict_t::ignored ) )
				return false;

			// onto a plate that hangs on a moving part, set going before the takeoff or after it.
			return verdict_is( jump_onto_plate( 15 ), kind_t::floor, verdict_t::required ) &&
			       verdict_is( jump_onto_plate( 25 ), kind_t::floor, verdict_t::trusted );
		}

		// past a door (at 30) that opened before the takeoff, or after it: by
		// the runner, or by the partner's own press in the air.
		bool verdicts_past_doors( ) {
			for( const std::int32_t open : { 15, 25 } ) {
				for( const std::int32_t press : { 0, 18, 23 } ) {
					body_run_t door;
					door.jump( );
					door.door( { 118.0f, 0.0f, 40.0f }, 1, open, 60 );
					door.runner_at( 0, { 500.0f, 0.0f, 0.0f } );
					partner_outcome_t outcome{ };
					outcome.m_tick = press;
					outcome.m_kind = outcome_kind_t::press;
					door.m_demo.m_outcomes.push_back( outcome );
					door.build( );

					verdict_t expected = press == 23 ? verdict_t::ignored : verdict_t::trusted;

					if( open == 15 )
						expected = verdict_t::required;

					if( !verdict_is( door, kind_t::gate, expected ) )
						return false;
				}
			}

			return true;
		}

		bool test_verdicts( ) {
			// what is placed, the other floors, and doors.
			if( !verdicts_of_what_is_placed( ) || !verdicts_of_other_floors( ) || !verdicts_past_doors( ) )
				return false;

			// what the recording can't describe: no portals there, or no runner at the takeoff.
			body_run_t bare = jump_through( 1, 25 );
			bare.m_demo.m_gates.clear( );
			bare.build( );
			body_run_t unseen = jump_through( 1, 25 );
			unseen.m_runner.m_moments.clear( );
			unseen.build( );

			return verdict_is( bare, kind_t::trip, verdict_t::ignored ) &&
			       verdict_is( unseen, kind_t::trip, verdict_t::ignored );
		}

		// ---- choice ----------------------------------------------------------------------

		// on the ground a step or a jump that can't be made is stood before, in
		// the air one is a release.
		bool test_next_step( ) {
			const body_run_t run  = jump_through( 1, 15 );
			const auto       next = [ & ]( std::int32_t tick, body_game_t& game ) {
                return next_step( run.m_demo, tick, game.world( ) );
			};

			const auto is = []( const body_step_t& step, body_choice_t choice, body_reason_t reason ) {
				return step.m_choice == choice && step.m_reason == reason;
			};

			// with all there every step is taken.
			const std::int32_t last = run.m_demo.m_moments.back( ).m_tick;
			body_game_t        game;

			for( std::int32_t tick = -1; tick <= last; ++tick ) {
				if( !is( next( tick, game ), body_choice_t::go, body_reason_t::none ) )
					return false;
			}

			// without the pair: stood before the takeoff, released in the flight.
			game.m_pair = false;

			if( !is( next( 19, game ), body_choice_t::go, body_reason_t::none ) ||
			    !is( next( 20, game ), body_choice_t::stand, body_reason_t::portals ) ||
			    !is( next( 25, game ), body_choice_t::go, body_reason_t::none ) ||
			    !is( next( 30, game ), body_choice_t::release, body_reason_t::portals ) )
				return false;

			// the same with the runner in the way.
			game.m_pair   = true;
			game.m_in_way = runner_entity;

			if( !is( next( 5, game ), body_choice_t::stand, body_reason_t::runner ) ||
			    !is( next( 20, game ), body_choice_t::stand, body_reason_t::runner ) ||
			    !is( next( 25, game ), body_choice_t::release, body_reason_t::runner ) ||
			    !is( next( last, game ), body_choice_t::go, body_reason_t::none ) )
				return false;

			// it isn't them it waits for while the pair of its jump is missing too.
			game.m_pair = false;

			return is( next( 20, game ), body_choice_t::stand, body_reason_t::portals );
		}

		// ---- the world record demos ------------------------------------------------------

		// a board demo and its run's other one, as Replay::load reads them, with
		// the body built.
		bool load_pair( const std::string& bytes, const std::string& other, const std::string& game, body_run_t& run ) {
			// the demo as the partner, with its robot.
			const auto*   data   = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
			const auto*   theirs = reinterpret_cast< const std::uint8_t* >( other.data( ) );
			const robot_t robot  = demos::recorded_robot( data, bytes.size( ) );
			replay_demo_t demo;

			if( !read_replay( data, bytes.size( ), robot == robot_t::orange ? 1 : 0, 0, demo ) ||
			    !demos::read_robot_track( data, bytes.size( ), robot, run.m_partner ) ||
			    !share_gates( theirs, other.size( ), demo ) ||
			    !demos::read_robot_track( theirs, other.size( ),
			                              robot == robot_t::blue ? robot_t::orange : robot_t::blue, run.m_runner ) )
				return false;

			// the run's timer, the map's inputs and outputs, and where the path jumps.
			share_timer( theirs, other.size( ), demo );
			demos::map_io_t io;
			const bool      has_io = demos::read_map_io( demos::map_file( game, demo.m_map ), io );
			mark_trips( demo.m_moments, run.m_partner.m_trips, demo.m_gates );
			mark_trips( run.m_runner, demo.m_gates );
			build_links( demo, has_io ? &io : nullptr, &run.m_runner, &run.m_partner );

			// a guest's grounds come from the host's demo.
			demos::robot_track_t host;

			if( demo.m_lag > 0 && demos::read_robot_track( theirs, other.size( ), robot, host ) )
				demos::take_grounds( run.m_partner, host );

			run.m_demo = std::move( demo );
			run.build( );

			return true;
		}

		// the recording's own world at a tick.
		struct recorded_t {
			const replay_demo_t* m_demo;
			std::int32_t         m_tick;
		};

		// only the sweep for the floor finds something.
		bool recorded_sweep( void*, const vector_t&, const vector_t&, const vector_t&, const vector_t&,
		                     const std::int32_t* only, std::size_t, std::int32_t, sweep_t& out ) {
			out.m_hit = !only;
			return true;
		}

		bool recorded_pair_serves( void* context, const demos::gate_t& entry, const demos::gate_t& exit ) {
			const std::int32_t tick = static_cast< recorded_t* >( context )->m_tick;
			return entry.m_open <= tick && exit.m_open <= tick;
		}

		// a carrier out of a portal is there once that portal is.
		bool recorded_carrier_serves( void* context, const demos::carrier_use_t& use, std::int32_t ) {
			const recorded_t& now    = *static_cast< recorded_t* >( context );
			const auto        opened = [ & ]( const demos::gate_t& gate ) {
                return gate.m_kind == gate_kind_t::portal && gate.m_entity == use.m_source && gate.m_open <= now.m_tick;
			};

			return use.m_source < 0 || std::any_of( now.m_demo->m_gates.begin( ), now.m_demo->m_gates.end( ), opened );
		}

		bool recorded_gate_open( void* context, const demos::gate_change_t& state, std::int32_t age ) {
			return state.m_tick + age <= static_cast< recorded_t* >( context )->m_tick;
		}

		body_world_t recorded_world( recorded_t& now ) {
			static const std::vector< body_entities_t > no_entities( 4096 );
			body_world_t                                world{ };
			world.m_context        = &now;
			world.m_sweep          = recorded_sweep;
			world.m_pair_serves    = recorded_pair_serves;
			world.m_carrier_serves = recorded_carrier_serves;
			world.m_gate_open      = recorded_gate_open;
			world.m_portal_near    = []( void*, const vector_t&, float ) { return false; };
			world.m_gate_entities  = no_entities.data( );

			return world;
		}

		// what the world record demos had, over all of them.
		struct totals_t {
			std::size_t m_runs{ }, m_flights{ }, m_unknown{ }, m_trips{ };
			std::size_t m_verdicts[ 4 ][ 3 ]{ };
		};

		// no step after the run's start is blocked in the recording's own world.
		bool steps_are_free( const replay_demo_t& demo, const std::string& name ) {
			recorded_t         now{ &demo, 0 };
			const body_world_t world = recorded_world( now );
			bool               free  = true;

			for( std::int32_t tick = demo.m_run_start + 1;
			     tick < static_cast< std::int32_t >( demo.m_on_ground.size( ) ); ++tick ) {
				now.m_tick                 = tick;
				const body_reason_t reason = step_blocked( demo, tick, world );

				if( reason != body_reason_t::none ) {
					std::printf( "    %s (%s): step %d is blocked, reason %d\n", name.c_str( ), demo.m_map, tick,
					             static_cast< int >( reason ) );
					free = false;
				}
			}

			return free;
		}

		// nor is anything missing at a takeoff.
		bool jumps_are_free( const replay_demo_t& demo, const std::string& name, totals_t& totals ) {
			recorded_t         now{ &demo, 0 };
			const body_world_t world = recorded_world( now );
			bool               free  = true;

			for( const flight_t& flight : demo.m_flights ) {
				if( flight.m_takeoff < demo.m_run_start )
					continue;

				// count the flight and its items' verdicts.
				++totals.m_flights;

				for( std::size_t index = flight.m_first_item; index < flight.m_first_item + flight.m_item_count;
				     ++index )
					++totals.m_verdicts[ static_cast< int >( demo.m_items[ index ].m_kind ) ]
					                   [ static_cast< int >( demo.m_items[ index ].m_verdict ) ];

				// ask at the takeoff, with the runner where the run's was.
				now.m_tick          = flight.m_takeoff;
				body_world_t at     = world;
				at.m_runner.m_known = runner_place( demo.m_runner_moments, flight.m_takeoff, at.m_runner.m_position );

				const body_reason_t reason = flight_blocked( demo, flight, at );

				if( reason != body_reason_t::none ) {
					std::printf( "    %s (%s): the jump at %d is blocked, reason %d\n", name.c_str( ), demo.m_map,
					             flight.m_takeoff, static_cast< int >( reason ) );
					free = false;
				}
			}

			return free;
		}

		// the path's jumps through portals, and those the recording has no portals for.
		void count_trips( const replay_demo_t& demo, totals_t& totals ) {
			for( const body_item_t& item : demo.m_items ) {
				totals.m_trips += item.m_kind == body_item_kind_t::trip && item.m_tick > demo.m_run_start;
				totals.m_unknown += item.m_kind == body_item_kind_t::trip && item.m_tick > demo.m_run_start &&
				                    item.m_gates[ 0 ] < 0;
			}
		}

		// a partner whose world is the recording's own never stands: no step is
		// blocked, and at no takeoff is anything missing.
		bool test_world_records( ) {
			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			const std::string game   = os::environment_variable( "P2SR_TEST_GAME" );
			std::error_code   error;

			if( folder.empty( ) || game.empty( ) || !std::filesystem::is_directory( folder, error ) ) {
				std::printf( "    partner body world records: skipped (no P2SR_TEST_DEMOS demos or P2SR_TEST_GAME)\n" );
				return true;
			}

			bool     passed = true;
			totals_t totals;

			// every board demo with its other one.
			for( const std::string& name : names_in( std::filesystem::u8path( folder ) ) ) {
				std::string bytes, other;

				if( name.rfind( "board_", 0 ) != 0 || !ends_with( name, ".dem" ) ||
				    !read_file( folder + "/" + name, bytes, 64u << 20 ) )
					continue;

				// the run's other demo is the next or the one before, by id.
				for( const int step : { 1, -1, 2, -2 } ) {
					body_run_t run;

					if( !read_file( folder + "/board_" + std::to_string( std::atoi( name.c_str( ) + 6 ) + step ) +
					                    ".dem",
					                other, 64u << 20 ) ||
					    !load_pair( bytes, other, game, run ) )
						continue;

					const replay_demo_t& demo = run.m_demo;
					++totals.m_runs;

					passed &= steps_are_free( demo, name );
					passed &= jumps_are_free( demo, name, totals );
					count_trips( demo, totals );

					break;
				}
			}

			// say what was checked.
			std::printf(
			    "    partner body world records: %zu demos, %zu flights, %zu jumps of the path (%zu without portals)\n",
			    totals.m_runs, totals.m_flights, totals.m_trips, totals.m_unknown );
			constexpr const char* kinds[]{ "trip", "funnel", "floor", "gate" };

			for( std::size_t kind = 0; kind < 4; ++kind )
				std::printf( "      %s: %zu required, %zu trusted, %zu ignored\n", kinds[ kind ],
				             totals.m_verdicts[ kind ][ 0 ], totals.m_verdicts[ kind ][ 1 ],
				             totals.m_verdicts[ kind ][ 2 ] );

			return passed;
		}

		constexpr test_t tests[]{
		    { "partner body step portals", test_step_portals },
		    { "partner body step way", test_step_way },
		    { "partner body step runner", test_step_runner },
		    { "partner body door state", test_door_state },
		    { "partner body stops at a door", test_stops_at_door },
		    { "partner body two doors of a name", test_two_doors_of_a_name },
		    { "partner body step floor", test_step_floor },
		    { "partner body part comes down", test_part_comes_down },
		    { "partner body step funnel", test_step_funnel },
		    { "partner body rest in a funnel", test_rest_funnel },
		    { "partner body rest in a hole", test_rest_hole },
		    { "partner body flights", test_flights },
		    { "partner body verdicts", test_verdicts },
		    { "partner body next step", test_next_step },
		    { "partner body world records", test_world_records },
		};
	}

	// the partner's body tests go here, in this file only.
	const add_tests_t add{ tests };
}
