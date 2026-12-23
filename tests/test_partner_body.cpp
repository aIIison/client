#include "demo_files/demo_robot_track.h"
#include "demos/demos.h"
#include "demo_files/map_io.h"
#include "files.h"
#include "recorded_partner/partner_body.h"
#include "recorded_partner/partner_links.h"
#include "recorded_partner/replay.h"
#include "tests.h"
#include "text.h"
#include "user_data.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <tuple>
#include <vector>

// the partner's body (#1550, docs/recorded_partner.md, "The partner's body"): the
// rules on tracks made here in a game made here, then the world record demos
// in the world they were recorded in.
namespace p2sr::tests {
	namespace {
		using namespace recorded_partner;
		using demos::gate_kind_t;

		constexpr std::int32_t runner_entity{ 1 };
		constexpr std::int32_t partner_entity{ 2 };
		constexpr std::int32_t door_entity{ 40 };
		constexpr std::int32_t bridge_entity{ 50 };

		// ---- a run ----------------------------------------------------------------------

		// orange plays the partner (its portals are player 2's), blue the runner.
		struct run_t {
			replay_demo_t        m_demo;
			demos::robot_track_t m_partner;
			demos::robot_track_t m_runner;

			run_t( ) {
				m_demo.m_robot     = robot_t::orange;
				m_demo.m_run_start = 0;
				m_partner.m_robot  = robot_t::orange;
				m_runner.m_robot   = robot_t::blue;
				m_partner.m_grounds.push_back( { 0, 0 } );
			}

			// the partner along x at 4 units a tick, at height, from the last moment on.
			void walk( std::int32_t last, float height = 0.0f ) {
				for( std::int32_t tick = m_demo.m_moments.empty( ) ? 0 : m_demo.m_moments.back( ).m_tick + 1;
				     tick <= last; ++tick )
					m_demo.m_moments.push_back(
					    { tick, { static_cast< float >( tick ) * 4.0f, 0.0f, height }, { }, { }, 0u, 0u, tick } );
			}

			// the runner at a place from a tick on, to the track's end.
			void runner_at( std::int32_t from, const vector_t& place ) {
				for( std::int32_t tick = from; tick <= m_demo.m_moments.back( ).m_tick; ++tick )
					m_runner.m_moments.push_back( { tick, place, { }, false } );
			}

			void gate( const char* name, gate_kind_t kind, std::int32_t open, std::int32_t close, const vector_t& at,
			           std::int32_t owner = 0, std::int32_t entity = 0 ) {
				demos::gate_t one{ };
				copy_text( one.m_name, sizeof( one.m_name ), name );
				one.m_kind     = kind;
				one.m_open     = open;
				one.m_close    = close;
				one.m_position = at;
				one.m_owner    = owner;
				one.m_entity   = entity;
				m_demo.m_gates.push_back( one );
			}

			// a door at a place and the ticks its animation changed, to 2 (shut),
			// 1 (open) and 2 again. its gate is the wrong way round, as an airlock's is.
			void door( const vector_t& at, std::int32_t shut, std::int32_t open, std::int32_t shut_again ) {
				gate( "airlock-door1", gate_kind_t::door, shut, open, at );
				std::int64_t value{ 2 };

				for( const std::int32_t tick : { shut, open, shut_again } ) {
					demos::gate_change_t change{ };
					change.m_tick  = tick;
					change.m_kind  = gate_kind_t::door;
					change.m_prop  = demos::gate_prop_t::sequence;
					change.m_value = value;
					copy_text( change.m_name, sizeof( change.m_name ), "airlock-door1-panel_1" );
					m_demo.m_gate_changes.push_back( change );
					value = 3 - value;
				}
			}

			// the partner in the air from its jump after tick 20 to its landing on
			// ground at 40. the packet after shows it.
			void jump( std::int32_t ground = 0 ) {
				walk( 20 );
				walk( 39, 40.0f );
				walk( 60 );
				m_partner.m_grounds.push_back( { 22, -1 } );
				m_partner.m_grounds.push_back( { 41, ground } );
			}

			void build( ) {
				build_body( m_demo, m_partner, &m_runner );
			}
		};

		// ---- a game ---------------------------------------------------------------------

		// what the rules are told, and what they asked.
		struct game_t {
			bool         m_floor{ true };
			float        m_floor_solid{ 1e6f };  // a hull this wide starts in what stands on the floor
			float        m_floor_missed{ };      // one this narrow is beside it
			float        m_floor_rise{ };        // how much deeper it has to be looked for
			float        m_floor_depth{ };       // how far it was
			bool         m_pair{ true };
			std::int32_t m_pair_until{ 1000 };  // only one placed before this tick
			bool         m_carrier{ true };
			bool         m_gate{ true };
			std::int32_t m_gate_age{ 1000 };
			bool         m_portal{ };
			std::int32_t m_in_way{ -1 };    // the entity a sweep of the body hits
			std::int32_t m_inside{ -1 };    // the one it starts in
			float        m_way_to{ 1e6f };  // m_in_way is only in the way of steps from before here

			std::int32_t m_owner{ };        // the pair asked about
			vector_t     m_runner_mins{ };  // the body against the runner, and how far it went
			float        m_runner_moved{ };
			vector_t     m_mins{ };
			vector_t     m_maxs{ };
			int          m_sweeps{ };
			int          m_floors{ };

			std::int32_t    m_runner{ runner_entity };
			std::int32_t    m_bridge{ bridge_entity };
			std::int32_t    m_door{ door_entity };
			body_entities_t m_door_entities{ &m_door, 1 };

			body_world_t world( ) {
				body_world_t world{ };
				world.m_context = this;
				world.m_sweep   = []( void* context, const vector_t& from, const vector_t& to, const vector_t& mins,
                                    const vector_t& maxs, const std::int32_t* only, std::size_t count,
                                    std::int32_t skip, sweep_t& out ) {
                    game_t& game = *static_cast< game_t* >( context );

                    if( !only ) {
                        ++game.m_floors;
                        game.m_floor_depth = from.m_z - to.m_z;
                        out.m_start_solid  = maxs.m_x >= game.m_floor_solid;
                        out.m_hit          = out.m_start_solid ||
                                    ( game.m_floor && maxs.m_x > game.m_floor_missed && skip == partner_entity &&
                                      game.m_floor_depth >= floor_over + floor_under + game.m_floor_rise );

                        return true;
                    }

                    const bool runner = only[ 0 ] == runner_entity;
                    if( runner ) {
                        game.m_runner_mins  = mins;
                        game.m_runner_moved = apart( from, to );
                    }
                    else {
                        ++game.m_sweeps;
                        game.m_mins = mins;
                        game.m_maxs = maxs;
                    }

                    const auto listed = [ & ]( std::int32_t entity ) {
                        return std::find( only, only + count, entity ) != only + count;
                    };

                    out.m_start_solid = listed( game.m_inside );
                    out.m_hit         = out.m_start_solid || ( from.m_x < game.m_way_to && listed( game.m_in_way ) );

                    return true;
				};

				world.m_pair_serves = []( void* context, const demos::gate_t& entry, const demos::gate_t& exit ) {
					game_t& game = *static_cast< game_t* >( context );
					game.m_owner = entry.m_owner == exit.m_owner ? entry.m_owner : 0;

					return game.m_pair && exit.m_open < game.m_pair_until;
				};

				world.m_carrier_serves = []( void* context, const demos::carrier_use_t& ) {
					return static_cast< game_t* >( context )->m_carrier;
				};

				world.m_gate_open = []( void* context, const demos::gate_change_t& state, std::int32_t age ) {
					game_t& game = *static_cast< game_t* >( context );
					return game.m_gate && state.m_value == 1 && game.m_gate_age >= age;
				};

				world.m_portal_near = []( void* context, const vector_t&, float reach ) {
					return static_cast< game_t* >( context )->m_portal && reach == portal_zone;
				};

				world.m_runner.m_known  = true;
				world.m_runner_entity   = m_runner;
				world.m_players_collide = true;
				world.m_bridges         = { &m_bridge, 1 };
				world.m_gate_entities   = &m_door_entities;

				return world;
			}
		};

		body_reason_t step( const run_t& run, std::int32_t tick, game_t& game ) {
			return step_blocked( run.m_demo, tick, game.world( ) );
		}

		// the run's one flight, with the runner this far from where the run's was.
		body_reason_t takeoff( const run_t& run, game_t& game, float away = 0.0f ) {
			body_world_t world = game.world( );

			if( !run.m_runner.m_moments.empty( ) )
				world.m_runner.m_position = run.m_runner.m_moments[ 0 ].m_position;

			world.m_runner.m_position.m_x += away;
			return flight_blocked( run.m_demo, run.m_demo.m_flights[ 0 ], world );
		}

		// the run has one flight with one item, and its verdict.
		bool verdict_is( const run_t& run, body_item_kind_t kind, body_verdict_t verdict ) {
			const replay_demo_t& demo = run.m_demo;

			const bool ok = demo.m_flights.size( ) == 1 && demo.m_flights[ 0 ].m_item_count == 1 &&
			                demo.m_items[ demo.m_flights[ 0 ].m_first_item ].m_kind == kind &&
			                demo.m_items[ demo.m_flights[ 0 ].m_first_item ].m_verdict == verdict;
			if( !ok )
				std::printf( "    verdict: wanted item %d with verdict %d, %zu flights, %zu items\n",
				             static_cast< int >( kind ), static_cast< int >( verdict ), demo.m_flights.size( ),
				             demo.m_items.size( ) );

			return ok;
		}

		// ---- steps -----------------------------------------------------------------------

		// on foot through a pair of owner's portals on the step to tick 11.
		run_t through_portals( std::int32_t owner ) {
			run_t run;
			run.walk( 20 );

			for( std::size_t index = 11; index < run.m_demo.m_moments.size( ); ++index )
				run.m_demo.m_moments[ index ].m_position.m_y = 2000.0f;

			run.gate( "one", gate_kind_t::portal, 5, -1, { 48.0f, 0.0f, 54.0f }, owner );
			run.gate( "two", gate_kind_t::portal, 5, -1, { 40.0f, 2000.0f, 54.0f }, owner );
			run.build( );

			return run;
		}

		bool test_step_portals( ) {
			for( const std::int32_t owner : { 1, 2 } ) {
				const run_t run = through_portals( owner );
				game_t      game;

				if( step( run, 11, game ) != body_reason_t::none || game.m_owner != owner || game.m_sweeps != 0 )
					return false;

				game.m_pair = false;

				if( step( run, 11, game ) != body_reason_t::portals || step( run, 10, game ) != body_reason_t::none ||
				    step( run, 12, game ) != body_reason_t::none )
					return false;
			}

			// a jump the recording has no portals for isn't checked, or swept.
			run_t run = through_portals( 1 );
			run.m_demo.m_gates.clear( );
			run.build( );
			game_t game;
			game.m_pair = false;

			return step( run, 11, game ) == body_reason_t::none && game.m_sweeps == 0;
		}

		bool test_step_way( ) {
			// past a door in the middle of its open state, from 30 to 70: at 50.
			run_t run;
			run.walk( 100 );
			run.door( { 198.0f, 0.0f, 20.0f }, 1, 30, 70 );
			run.build( );

			game_t game;
			game.m_gate = false;

			if( step( run, 50, game ) != body_reason_t::none || game.m_sweeps != 2 || game.m_floors != 0 ||
			    game.m_mins.m_x != -body_half || game.m_mins.m_z != body_lift || game.m_maxs.m_y != body_half ||
			    game.m_maxs.m_z != body_top || game.m_runner_mins.m_x != -body_half || game.m_runner_mins.m_z != 0.0f )
				return false;

			// in the runner's way, also near a portal; not when the robots don't block each other.
			game.m_in_way = runner_entity;

			for( const bool near : { true, false } ) {
				game.m_portal = near;

				if( step( run, 50, game ) != body_reason_t::runner )
					return false;
			}

			body_world_t apart_robots      = game.world( );
			apart_robots.m_players_collide = false;

			if( step_blocked( run.m_demo, 50, apart_robots ) != body_reason_t::none )
				return false;

			// what it is in already doesn't hold it, nor hides the rest.
			for( const std::int32_t inside : { runner_entity, bridge_entity, door_entity } ) {
				game_t in;
				in.m_gate   = false;
				in.m_inside = inside;

				if( step( run, 50, in ) != body_reason_t::none )
					return false;
			}

			game_t leaf;
			leaf.m_gate   = false;
			leaf.m_inside = door_entity;
			leaf.m_in_way = bridge_entity;

			if( step( run, 50, leaf ) != body_reason_t::bridge )
				return false;

			// in one part of a door, with its other in the way.
			const std::int32_t parts[]{ door_entity, door_entity + 1 };
			leaf.m_door_entities = { parts, 2 };
			leaf.m_in_way        = door_entity + 1;

			if( step( run, 50, leaf ) != body_reason_t::door )
				return false;

			game.m_in_way = bridge_entity;

			if( step( run, 50, game ) != body_reason_t::bridge )
				return false;

			// the door only while the recording had it open: shut before and after.
			game.m_in_way = door_entity;

			for( const std::int32_t tick : { 30, 50, 69 } ) {
				if( step( run, tick, game ) != body_reason_t::door )
					return false;
			}

			if( step( run, 29, game ) != body_reason_t::none || step( run, 70, game ) != body_reason_t::none )
				return false;

			// ours has been open for as long as the run's, 20 ticks at 50: its
			// panels may be a tick behind. not for as long: they are in the way.
			game.m_gate = true;

			for( const std::int32_t age : { 20, 19 } ) {
				game.m_gate_age = age;

				if( step( run, 50, game ) != ( age == 20 ? body_reason_t::none : body_reason_t::door ) )
					return false;
			}

			// partly in a portal, no door or bridge is swept.
			const int sweeps = game.m_sweeps;
			game.m_portal    = true;

			if( step( run, 50, game ) != body_reason_t::none || game.m_sweeps != sweeps )
				return false;

			run.m_demo.m_runner_states = { { 0, 0.0f, true, true } };
			game.m_portal              = false;

			return step( run, 50, game ) == body_reason_t::door && game.m_maxs.m_z == body_top_ducked;
		}

		// the runner at a portal's exit, and under the partner: only where the
		// run's landed on them does the body end over its feet.
		bool test_step_runner( ) {
			const run_t trip = through_portals( 1 );
			game_t      exit;
			exit.m_inside = runner_entity;

			if( step( trip, 11, exit ) != body_reason_t::runner || exit.m_runner_moved != 0.0f ||
			    step( trip, 12, exit ) != body_reason_t::none )
				return false;

			// one ahead of it in the air, touching it at 25, moves on in the same tick;
			// one who comes at it from farther away isn't in its step.
			run_t flies;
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
				game_t       game;
				body_world_t world        = game.world( );
				world.m_runner.m_velocity = { one.m_speed, 0.0f, 0.0f };
				world.m_sweep = []( void*, const vector_t&, const vector_t& to, const vector_t&, const vector_t&,
				                    const std::int32_t* only, std::size_t, std::int32_t, sweep_t& out ) {
					out       = { };
					out.m_hit = only && *only == runner_entity && to.m_x > 100.0f;

					return true;
				};

				if( step_blocked( flies.m_demo, one.m_tick, world ) != one.m_reason )
					return false;
			}

			run_t under;
			under.jump( runner_entity );
			under.build( );
			game_t game;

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
			for( const std::int32_t waits : { 0, 30 } ) {
				run_t run;
				run.walk( 40 );

				for( std::int32_t tick = 41; tick <= 40 + waits; ++tick )
					run.m_demo.m_moments.push_back( { tick, { 160.0f, 0.0f, 0.0f }, { }, { }, 0u, 0u, tick } );

				for( std::int32_t tick = 41 + waits; tick <= 80 + waits; ++tick )
					run.m_demo.m_moments.push_back(
					    { tick, { 4.0f * static_cast< float >( tick - waits ), 0.0f, 0.0f }, { }, { }, 0u, 0u, tick } );

				// its middle is passed on the step to 46, 16 units after 42.
				run.door( { 182.0f, 0.0f, 20.0f }, 1, 35 + waits, 45 + waits );
				run.build( );

				const auto item =
				    std::find_if( run.m_demo.m_items.begin( ), run.m_demo.m_items.end( ),
				                  []( const body_item_t& one ) { return one.m_kind == body_item_kind_t::gate; } );
				if( item == run.m_demo.m_items.end( ) || item->m_tick != 46 + waits ||
				    run.m_demo.m_gate_changes[ static_cast< std::size_t >( item->m_state ) ].m_tick != 35 + waits )
					return false;
			}

			return true;
		}

		bool test_step_floor( ) {
			// on the world, on a bridge (or the runner) from 10, on the world again
			// from 20, or up to a packet earlier.
			for( const std::int32_t under : { bridge_entity, runner_entity } ) {
				run_t run;
				run.walk( 30 );
				run.m_partner.m_grounds.push_back( { 11, under } );
				run.m_partner.m_grounds.push_back( { 21, 0 } );
				run.build( );
				game_t game;
				game.m_floor = false;

				if( step( run, 9, game ) != body_reason_t::none || step( run, 20, game ) != body_reason_t::none ||
				    game.m_floors != 0 )
					return false;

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

				if( step( run, 15, game ) != body_reason_t::floor )
					return false;
			}

			// one it lands on at 40 may come max_step ticks late and lie a step lower, a
			// bridge not; one out of a portal is there when that portal is.
			for( const std::int32_t source : { -2, -1, 5 } ) {
				const bool bridge = source != -2;
				run_t      run;
				run.jump( bridge_entity );

				if( bridge )
					run.m_demo.m_carriers.push_back(
					    { 30, 60, partner_entity, demos::carrier_kind_t::bridge, -1, -1, source } );

				run.build( );
				game_t game;
				game.m_floor = false;

				if( step( run, 43, game ) != ( source == -1 ? body_reason_t::floor : body_reason_t::none ) ||
				    step( run, 44, game ) != ( source == 5 ? body_reason_t::none : body_reason_t::floor ) ||
				    game.m_floor_depth != floor_over + ( bridge ? floor_under : floor_over ) )
					return false;
			}

			// one that takes it up is looked for under the place it leaves, one that
			// takes it down under the next (Propulsion Retrieval's plates at 884).
			for( const float rise : { 12.0f, -12.0f } ) {
				run_t run;
				run.walk( 30 );
				run.m_partner.m_grounds.push_back( { 11, bridge_entity } );

				for( demos::demo_moment_t& moment : run.m_demo.m_moments )
					moment.m_position.m_z = rise * static_cast< float >( moment.m_tick );

				run.build( );
				game_t game;
				game.m_floor_rise = std::max( rise, 0.0f );

				if( step( run, 15, game ) != body_reason_t::none )
					return false;
			}

			// in a portal it stands on what is at the pair's other end: the floor
			// is there when ours is under it, or the pair is.
			run_t run;
			run.walk( 30 );
			run.m_partner.m_grounds.push_back( { 11, bridge_entity } );
			run.gate( "one", gate_kind_t::portal, 5, -1, run.m_demo.m_moments[ 12 ].m_position, 1 );
			run.gate( "two", gate_kind_t::portal, 5, -1, { 0.0f, 5000.0f, 0.0f }, 1 );
			run.m_demo.m_gates[ 0 ].m_portal = 1;
			run.m_demo.m_gates[ 1 ].m_portal = 2;
			run.build( );
			game_t game;
			game.m_floor = false;

			if( step( run, 12, game ) != body_reason_t::none )
				return false;

			game.m_pair = false;
			return step( run, 12, game ) == body_reason_t::floor;
		}

		bool test_step_funnel( ) {
			run_t run;
			run.walk( 30 );
			run.m_demo.m_carriers.push_back( { 10, 20, partner_entity, demos::carrier_kind_t::funnel, 60, 61, -1 } );
			run.build( );
			game_t game;

			if( step( run, 10, game ) != body_reason_t::none )
				return false;

			game.m_carrier = false;
			return step( run, 9, game ) == body_reason_t::none && step( run, 10, game ) == body_reason_t::funnel &&
			       step( run, 19, game ) == body_reason_t::funnel && step( run, 20, game ) == body_reason_t::none;
		}

		// Funnel Catch's blue (#1555): up a funnel to the ceiling it ends at, still there
		// until its crouch takes it through its own portal, whose other end it
		// placed three ticks before.
		bool test_rest_funnel( ) {
			run_t run;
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

			run.m_partner.m_grounds.push_back( { 22, -1 } );
			run.m_partner.m_funnels.push_back( { 22, 60 } );
			run.m_demo.m_carriers.push_back( { 21, 50, partner_entity, demos::carrier_kind_t::funnel, 60, 61, -1 } );

			for( std::int32_t tick = 0; tick <= 60; ++tick ) {
				demos::demo_usercmd_t command{ };
				command.m_tick              = tick;
				command.m_command.m_buttons = tick < 45 ? 0u : button_duck;
				run.m_demo.m_commands.push_back( command );
				run.m_partner.m_moments.push_back(
				    { tick, run.m_demo.m_moments[ static_cast< std::size_t >( tick ) ].m_position, { }, tick > 51 } );
			}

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

			// it rests from when it is still to its crouch, and the rest is no flight.
			const std::vector< flight_t >& flights = run.m_demo.m_flights;
			const bool                     rested  = !rests_at( run.m_demo, 25 ) && rests_at( run.m_demo, 40 ) &&
			                    rests_at( run.m_demo, 44 ) && !rests_at( run.m_demo, 45 ) && flights.size( ) == 2 &&
			                    flights[ 0 ].m_takeoff == 20 && flights[ 1 ].m_takeoff == 44;

			// without the funnel it has nothing to rest in.
			game_t     game;
			const bool held = floor_there( run.m_demo, 40, game.world( ) );
			game.m_carrier  = false;
			const bool gone = !floor_there( run.m_demo, 40, game.world( ) );

			// its portal is there for the step through it, however its shot went.
			partner_outcome_t shot    = run.m_demo.m_outcomes[ 1 ];
			const bool        in_time = shot.m_needed == 51 && due_tick( shot ) == 49;
			shot.m_needed             = 49;
			const bool its_tick       = due_tick( shot ) == 49;
			shot.m_needed             = 100;
			const bool late           = due_tick( shot ) == 48 + outcome_late;

			// its shot was made and missed: on the run's tick, or the one after a
			// shot that waited, never later than without it.
			const auto missed = [ &shot ]( std::int32_t made ) {
				shot.m_shot = made;
				return due_tick( shot );
			};

			const bool made = missed( 47 ) == 48 && missed( 45 ) == 48 && missed( 50 ) == 51 &&
			                  missed( 60 ) == 48 + outcome_late;

			// a floor button is pressed the tick after the run's.
			partner_outcome_t press{ };
			press.m_kind = outcome_kind_t::press;
			press.m_tick = 48;

			const bool button = due_tick( press ) == 49;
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
			run_t run;
			run.jump( );
			run.m_demo.m_carriers.push_back( { 25, 35, partner_entity, demos::carrier_kind_t::funnel, 60, 61, -1 } );
			run.build( );

			const std::vector< flight_t >& flights = run.m_demo.m_flights;
			if( flights.size( ) != 1 || flights[ 0 ].m_takeoff != 20 || flights[ 0 ].m_landing != 40 ||
			    run.m_demo.m_on_ground.size( ) != 61 ||
			    !verdict_is( run, body_item_kind_t::funnel, body_verdict_t::required ) )
				return false;

			// up a slope, always on something: no flight.
			run_t slope;
			slope.walk( 60 );

			for( demos::demo_moment_t& moment : slope.m_demo.m_moments )
				moment.m_position.m_z = moment.m_position.m_x;

			slope.build( );

			if( !slope.m_demo.m_flights.empty( ) )
				return false;

			// a track that ends in the air has no landing, one that starts in it no takeoff.
			run_t ends;
			ends.walk( 30 );
			ends.m_partner.m_grounds = { { 0, -1 }, { 5, 0 }, { 26, -1 } };
			ends.build( );

			return ends.m_demo.m_flights.size( ) == 1 && ends.m_demo.m_flights[ 0 ].m_takeoff == 24 &&
			       ends.m_demo.m_flights[ 0 ].m_landing == -1;
		}

		// a jump through a pair of owner's portals, the later one placed at a tick.
		run_t jump_through( std::int32_t owner, std::int32_t placed ) {
			run_t run;
			run.jump( );

			for( std::size_t index = 31; index < run.m_demo.m_moments.size( ); ++index )
				run.m_demo.m_moments[ index ].m_position.m_y = 2000.0f;

			run.gate( "one", gate_kind_t::portal, 5, -1, { 120.0f, 0.0f, 54.0f }, owner );
			run.gate( "two", gate_kind_t::portal, placed, -1, { 124.0f, 2000.0f, 54.0f }, owner );
			run.runner_at( 0, { 500.0f, 0.0f, 0.0f } );
			run.build( );

			return run;
		}

		// a jump onto a bridge out of the runner's pair (its later portal placed
		// at a tick), or straight from its projector, switched on at a tick.
		run_t jump_onto( std::int32_t source, std::int32_t made ) {
			run_t run;
			run.jump( bridge_entity );

			if( source >= 0 ) {
				run.gate( "one", gate_kind_t::portal, 5, -1, { }, 1, source );
				run.gate( "two", gate_kind_t::portal, made, -1, { }, 1, source + 1 );
			}
			else if( made >= 0 ) {
				run.gate( "projector", gate_kind_t::projector, made, -1, { }, 0, 61 );
			}

			run.m_demo.m_carriers.push_back(
			    { 40, -1, partner_entity, demos::carrier_kind_t::bridge, bridge_entity, 61, source } );
			run.runner_at( 0, { 500.0f, 0.0f, 0.0f } );
			run.build( );

			return run;
		}

		// a jump onto the runner, there from a tick on and at away before it.
		run_t jump_onto_runner( float away, std::int32_t from ) {
			run_t run;
			run.jump( runner_entity );
			run.runner_at( 0, { 160.0f + away, 0.0f, -72.0f } );

			for( demos::track_moment_t& moment : run.m_runner.m_moments ) {
				if( moment.m_tick >= from )
					moment.m_position.m_x = 160.0f;
			}

			run.build( );
			return run;
		}

		// a jump onto a plate, a brush on a part of a moving part that is set going
		// at a tick and stops at 38.
		run_t jump_onto_plate( std::int32_t moves ) {
			run_t run;
			run.jump( 99 );
			run.m_partner.m_parents = { { 99, 98 }, { 98, 97 } };

			for( const auto& [ tick, value, entity ] :
			     { std::tuple{ 5, 1, 96 }, std::tuple{ moves, 1, 97 }, std::tuple{ 38, 0, 97 } } ) {
				demos::gate_change_t change{ };
				change.m_tick   = tick;
				change.m_kind   = gate_kind_t::mover;
				change.m_prop   = demos::gate_prop_t::movement;
				change.m_value  = value;
				change.m_entity = entity;
				run.m_demo.m_gate_changes.push_back( change );
			}

			run.runner_at( 0, { 500.0f, 0.0f, 0.0f } );
			run.build( );

			return run;
		}

		bool test_verdicts( ) {
			using kind_t    = body_item_kind_t;
			using verdict_t = body_verdict_t;

			// placed before the takeoff (19) or after it; its own after it is its own business.
			if( !verdict_is( jump_through( 1, 15 ), kind_t::trip, verdict_t::required ) ||
			    !verdict_is( jump_through( 1, 25 ), kind_t::trip, verdict_t::trusted ) ||
			    !verdict_is( jump_through( 2, 15 ), kind_t::trip, verdict_t::required ) ||
			    !verdict_is( jump_through( 2, 25 ), kind_t::trip, verdict_t::ignored ) )
				return false;

			if( !verdict_is( jump_onto( 70, 15 ), kind_t::floor, verdict_t::required ) ||
			    !verdict_is( jump_onto( 70, 25 ), kind_t::floor, verdict_t::trusted ) ||
			    !verdict_is( jump_onto( -1, -1 ), kind_t::floor, verdict_t::required ) ||
			    !verdict_is( jump_onto( -1, 25 ), kind_t::floor, verdict_t::trusted ) )
				return false;

			// a guest's packets have it on the bridge some ticks later.
			run_t late                         = jump_onto( 70, 15 );
			late.m_demo.m_carriers[ 0 ].m_tick = 43;
			late.build( );

			if( !verdict_is( late, kind_t::floor, verdict_t::required ) )
				return false;

			if( !verdict_is( jump_onto_runner( 30.0f, 30 ), kind_t::floor, verdict_t::required ) ||
			    !verdict_is( jump_onto_runner( 200.0f, 30 ), kind_t::floor, verdict_t::trusted ) )
				return false;

			// onto a lift or a cube.
			run_t lift;
			lift.jump( 99 );
			lift.build( );

			if( !verdict_is( lift, kind_t::floor, verdict_t::ignored ) )
				return false;

			// onto a plate that hangs on a moving part, set going before the takeoff or after it.
			if( !verdict_is( jump_onto_plate( 15 ), kind_t::floor, verdict_t::required ) ||
			    !verdict_is( jump_onto_plate( 25 ), kind_t::floor, verdict_t::trusted ) )
				return false;

			// past a door (at 30) that opened before the takeoff, or after it: by
			// the runner, or by the partner's own press in the air.
			for( const std::int32_t open : { 15, 25 } ) {
				for( const std::int32_t press : { 0, 18, 23 } ) {
					run_t door;
					door.jump( );
					door.door( { 118.0f, 0.0f, 40.0f }, 1, open, 60 );
					door.runner_at( 0, { 500.0f, 0.0f, 0.0f } );
					partner_outcome_t outcome{ };
					outcome.m_tick = press;
					outcome.m_kind = outcome_kind_t::press;
					door.m_demo.m_outcomes.push_back( outcome );
					door.build( );

					if( !verdict_is( door, kind_t::gate,
					                 open == 15    ? verdict_t::required
					                 : press == 23 ? verdict_t::ignored
					                               : verdict_t::trusted ) )
						return false;
				}
			}

			// what the recording can't describe: no portals there, or no runner at the takeoff.
			run_t bare = jump_through( 1, 25 );
			bare.m_demo.m_gates.clear( );
			bare.build( );
			run_t unseen = jump_through( 1, 25 );
			unseen.m_runner.m_moments.clear( );
			unseen.build( );

			return verdict_is( bare, kind_t::trip, verdict_t::ignored ) &&
			       verdict_is( unseen, kind_t::trip, verdict_t::ignored );
		}

		bool test_takeoff( ) {
			game_t none;
			none.m_floor = none.m_pair = none.m_carrier = none.m_gate = false;
			none.m_inside                                             = door_entity;

			game_t      all;
			const run_t required = jump_through( 1, 15 ), trusted = jump_through( 1, 25 );
			if( takeoff( required, all ) != body_reason_t::none || takeoff( required, none ) != body_reason_t::portals )
				return false;

			// in place, or not: at most ready_reach from the run's runner.
			if( takeoff( trusted, none, ready_reach ) != body_reason_t::none ||
			    takeoff( trusted, none, ready_reach + 1.0f ) != body_reason_t::ready ||
			    takeoff( trusted, all, 1000.0f ) != body_reason_t::none )
				return false;

			if( takeoff( jump_through( 2, 25 ), none, 1000.0f ) != body_reason_t::none )
				return false;

			// or where the run's runner placed it from, up to that tick (25, which
			// their moment of 26 shows).
			run_t runs = jump_through( 1, 25 );
			for( demos::track_moment_t& moment : runs.m_demo.m_runner_moments )
				moment.m_position.m_x = moment.m_tick < 24 ? 500.0f : moment.m_tick < 27 ? 1000.0f : 1500.0f;

			if( takeoff( runs, none, 500.0f ) != body_reason_t::none ||
			    takeoff( runs, none, 1000.0f ) != body_reason_t::ready ||
			    takeoff( runs, none, 0.0f ) != body_reason_t::none )
				return false;

			// a plate its moving part has yet to bring: on its way as long as the
			// run's was, it will be there; else the runner has to be in place.
			game_t moving     = none;
			moving.m_gate     = true;
			moving.m_gate_age = 6;

			const run_t before = jump_onto_plate( 15 ), after = jump_onto_plate( 25 );
			if( takeoff( before, none ) != body_reason_t::floor || takeoff( before, moving ) != body_reason_t::none ||
			    takeoff( after, none, 0.0f ) != body_reason_t::none ||
			    takeoff( after, none, 1000.0f ) != body_reason_t::ready ||
			    takeoff( after, moving, 1000.0f ) != body_reason_t::none )
				return false;

			moving.m_gate_age = 5;

			if( takeoff( before, moving ) != body_reason_t::floor )
				return false;

			// it goes through 6 ticks after they placed it: they are less than that behind.
			for( demos::track_moment_t& moment : runs.m_demo.m_runner_moments )
				moment.m_position.m_x = 500.0f + 20.0f * static_cast< float >( moment.m_tick );

			if( takeoff( runs, none, 20.0f * 16.0f ) != body_reason_t::none ||
			    takeoff( runs, none, 20.0f * 15.0f ) != body_reason_t::ready )
				return false;

			// each kind's own reason.
			run_t door;
			door.jump( );
			door.door( { 118.0f, 0.0f, 40.0f }, 1, 15, 60 );
			door.build( );
			run_t funnel;
			funnel.jump( );
			funnel.m_demo.m_carriers.push_back( { 25, 35, partner_entity, demos::carrier_kind_t::funnel, 60, 61, -1 } );
			funnel.build( );

			return takeoff( door, all ) == body_reason_t::none && takeoff( door, none ) == body_reason_t::door &&
			       takeoff( funnel, none ) == body_reason_t::funnel &&
			       takeoff( jump_onto( 70, 15 ), none ) == body_reason_t::floor;
		}

		// onto a bridge out of a portal the runner shoots only as it lands (Bridge
		// Fling): with them in place it steps there a command before our game has it,
		// no further, and not to get back on its track. a portal has to be there.
		bool test_step_onto_later( ) {
			game_t none;
			none.m_floor = none.m_pair = none.m_carrier = false;
			const auto at = [ & ]( const run_t& run, std::int32_t tick, float away, std::int32_t behind,
			                       bool trusts = true ) {
				body_world_t world        = none.world( );
				world.m_runner.m_position = { 500.0f + away, 0.0f, 0.0f };
				world.m_behind            = behind;
				world.m_trusts            = trusts;

				return step_blocked( run.m_demo, tick, world );
			};

			const run_t onto = jump_onto( 70, 40 ), through = jump_through( 1, 30 );

			const bool ok =
			    at( onto, 39, 0.0f, 0 ) == body_reason_t::none && at( onto, 40, 0.0f, 0 ) == body_reason_t::floor &&
			    at( onto, 40, 0.0f, 1 ) == body_reason_t::none && at( onto, 40, 1000.0f, 1 ) == body_reason_t::floor &&
			    at( onto, 40, 0.0f, 1, false ) == body_reason_t::floor &&
			    at( onto, 41, 0.0f, 1 ) == body_reason_t::floor && at( through, 31, 0.0f, 2 ) == body_reason_t::portals;
			if( !ok )
				std::printf( "    onto later: %d %d %d, through %d\n", static_cast< int >( at( onto, 40, 0.0f, 0 ) ),
				             static_cast< int >( at( onto, 40, 0.0f, 1 ) ),
				             static_cast< int >( at( onto, 41, 0.0f, 1 ) ),
				             static_cast< int >( at( through, 31, 0.0f, 2 ) ) );

			return ok;
		}

		// a jump through a pair of the runner's and, once they moved one of it at 25,
		// through that.
		run_t moved_jump( ) {
			run_t run = jump_through( 1, 25 );
			run.gate( "one", gate_kind_t::portal, 22, 25, { }, 1 );
			body_item_t before = run.m_demo.m_items[ run.m_demo.m_flights[ 0 ].m_first_item ];
			before.m_tick = before.m_until = 23;
			before.m_trusted_until         = 22;
			before.m_gates[ 0 ] = before.m_gates[ 1 ] = static_cast< std::int32_t >( run.m_demo.m_gates.size( ) ) - 1;
			run.m_demo.m_items.insert( run.m_demo.m_items.begin( ), before );
			++run.m_demo.m_flights[ 0 ].m_item_count;

			return run;
		}

		// it goes through a pair first that the runner made for this jump and moves in
		// it: with that one there it jumps, wherever they shoot from (Vertical Flings).
		bool test_takeoff_moved( ) {
			const run_t run = moved_jump( );
			game_t      game;
			const auto  jumps = [ & ]( float x ) {
                body_world_t world        = game.world( );
                world.m_runner.m_position = { x, 0.0f, 0.0f };

                return flight_blocked( run.m_demo, run.m_demo.m_flights[ 0 ], world );
			};

			game.m_pair       = false;
			const bool none   = jumps( 500.0f ) == body_reason_t::none && jumps( 2000.0f ) == body_reason_t::ready;
			game.m_pair       = true;
			game.m_pair_until = 25;

			return none && jumps( 2000.0f ) == body_reason_t::none;
		}

		// the run's runner goes 400 along x until 40 and then half of it back, 50 beside.
		bool test_in_time( ) {
			std::vector< demos::track_moment_t > moments;

			for( std::int32_t tick = 0; tick <= 61; ++tick )
				moments.push_back( { tick,
				                     { tick <= 41 ? static_cast< float >( tick - 1 ) * 10.0f
				                                  : static_cast< float >( 81 - tick ) * 10.0f,
				                       tick <= 41 ? 0.0f : 50.0f, 0.0f },
				                     { },
				                     false } );

			const auto ready = [ & ]( const vector_t& place ) {
				player_state_t runner{ };
				runner.m_position = place;
				runner.m_velocity = { 600.0f, 0.0f, 0.0f };
				runner.m_grounded = runner.m_known = true;

				return in_time( moments, 40, 60, 3, runner );
			};

			// at its end, less than 3 behind, or 3; on the way out beside the end.
			return ready( { 200.0f, 50.0f, 0.0f } ) && ready( { 380.0f, 0.0f, 0.0f } ) &&
			       !ready( { 370.0f, 0.0f, 0.0f } ) && !ready( { 220.0f, 0.0f, 0.0f } );
		}

		// before a jump to what the runner makes: they come by near its place long
		// before the run's was there, as that one did.
		bool test_takeoff_on_the_way( ) {
			run_t run = jump_through( 1, 25 );
			for( demos::track_moment_t& moment : run.m_demo.m_runner_moments )
				moment.m_position.m_x = 500.0f + 10.0f * static_cast< float >( std::min( moment.m_tick, 15 ) );

			const auto jumps = [ & ]( float x, float y, float speed ) {
				game_t game;
				game.m_pair                   = false;
				body_world_t world            = game.world( );
				world.m_runner.m_position     = { x, y, 0.0f };
				world.m_runner.m_velocity.m_x = speed;

				return flight_blocked( run.m_demo, run.m_demo.m_flights[ 0 ], world ) == body_reason_t::none;
			};

			// a little short of where the run's waited is there; 90 short isn't, 90 beside it is.
			return jumps( 630.0f, 0.0f, 0.0f ) && !jumps( 560.0f, 0.0f, 0.0f ) && !jumps( 560.0f, 0.0f, 600.0f ) &&
			       jumps( 650.0f, 90.0f, 600.0f );
		}

		// before a jump into the runner: only one who stands still, where the
		// run's runner didn't.
		bool test_takeoff_runner( ) {
			run_t run;
			run.jump( );
			run.runner_at( 0, { 500.0f, 0.0f, 0.0f } );
			run.build( );
			const vector_t on_path{ 130.0f, 0.0f, 0.0f };
			const auto     jumps = [ & ]( const vector_t& at, float speed, bool grounded, bool collide = true ) {
                game_t game;
                game.m_in_way                   = runner_entity;
                body_world_t world              = game.world( );
                world.m_runner.m_position       = at;
                world.m_runner.m_velocity.m_x   = speed;
                world.m_runner.m_grounded       = grounded;
                world.m_players_collide         = collide;
                const body_reason_t from_ground = flight_blocked( run.m_demo, run.m_demo.m_flights[ 0 ], world );

                return from_ground == body_reason_t::none;
			};

			if( jumps( on_path, 0.0f, true ) || !jumps( on_path, 100.0f, true ) || !jumps( on_path, 0.0f, false ) ||
			    !jumps( on_path, 0.0f, true, false ) || !jumps( { 1000.0f, 0.0f, 0.0f }, 0.0f, true ) )
				return false;

			// the run's stood there too, and moved on in time.
			run.m_runner.m_moments.clear( );
			run.runner_at( 0, on_path );
			run.build( );

			return jumps( on_path, 0.0f, true );
		}

		// a light bridge across the jump's way at 34, up in the run until a tick.
		bool test_takeoff_bridge( ) {
			run_t run;
			run.jump( );

			for( std::int32_t tick = 0; tick <= 60; ++tick )
				run.m_runner.m_moments.push_back(
				    { tick, { 500.0f, static_cast< float >( tick ) * 4.0f, 0.0f }, { }, false } );

			run.build( );
			const auto jumps = [ & ]( std::int32_t until, std::int32_t late, bool up = true ) {
				run.m_demo.m_bridges = { { 5, until, 61, 70, { 152.0f, -64.0f, 50.0f }, { 160.0f, 64.0f, 51.0f } } };
				game_t game;
				game.m_in_way    = up ? bridge_entity : -1;
				body_world_t now = game.world( );
				now.m_runner     = { };
				runner_place( run.m_demo.m_runner_moments, 20 - late, now.m_runner.m_position );
				now.m_runner.m_velocity = { 0.0f, 240.0f, 0.0f };
				now.m_runner.m_grounded = now.m_runner.m_known = true;
				const body_reason_t reason = flight_blocked( run.m_demo, run.m_demo.m_flights[ 0 ], now );

				return reason == body_reason_t::none ? 1 : reason == body_reason_t::bridge ? 0 : -1;
			};

			// the runner ends it at 30: up to 3 ticks late they still do in time.
			if( jumps( 30, 0 ) != 1 || jumps( 30, 3 ) != 1 || jumps( 30, 4 ) != 0 || jumps( 30, 4, false ) != 1 )
				return false;

			// gone before the takeoff; still up in the run too; ended by the partner's own shot.
			if( jumps( 15, 0 ) != 0 || jumps( -1, 10 ) != 1 || jumps( 50, 10 ) != 1 )
				return false;

			run.gate( "own", gate_kind_t::portal, 5, 30, { }, 2 );
			return jumps( 30, 10 ) == 1;
		}

		// where the run's robots touched in the air, ours aren't in each other's way.
		bool test_touch( ) {
			run_t run;
			run.jump( );

			// the partner is 40 units before the runner at 30, a width and robots_touch.
			run.runner_at( 0, { 160.0f, 0.0f, 0.0f } );
			run.build( );
			game_t game;
			game.m_in_way = runner_entity;

			return step( run, 29, game ) == body_reason_t::runner && step( run, 30, game ) == body_reason_t::none &&
			       step( run, 39, game ) == body_reason_t::none && step( run, 40, game ) == body_reason_t::runner;
		}

		// ---- release ---------------------------------------------------------------------

		// what it stands on, up to its takeoff, which the steps don't ask for. and
		// one released in the air at 24 (walks 4 units a tick, 40 up) takes its jump up
		// again at the tick nearest to it, up to the one it would be at by now.
		bool test_floor_and_take_up( ) {
			const run_t run = jump_onto( -1, -1 );
			game_t      game;

			if( !floor_there( run.m_demo, 45, game.world( ) ) )
				return false;

			game.m_floor = false;

			if( floor_there( run.m_demo, 45, game.world( ) ) || !floor_there( run.m_demo, 10, game.world( ) ) )
				return false;

			run_t off = jump_onto( -1, -1 );
			off.m_partner.m_grounds.push_back( { 50, -1 } );
			off.build( );

			const std::int32_t leaves = off.m_demo.m_flights.back( ).m_takeoff;
			if( leaves < 45 || floor_there( off.m_demo, leaves, game.world( ) ) ||
			    !floor_there( off.m_demo, leaves + 1, game.world( ) ) )
				return false;

			game.m_floor  = true;
			const auto up = [ & ]( std::int32_t last, float x, float z = 40.0f, bool grounded = false ) {
				return takes_up( run.m_demo, 24, last, { x, 0.0f, z }, grounded, game.world( ) );
			};

			if( up( 24, 96.0f ) != 24 || up( 30, 112.0f ) != 28 || up( 26, 112.0f ) != 26 ||
			    up( 30, 96.0f, 40.0f - jump_reach ) != 24 || up( 30, 96.0f, 39.0f - jump_reach ) != -1 ||
			    takes_up( run.m_demo, 45, 45, { 180.0f, 0.0f, 0.0f }, false, game.world( ) ) != -1 )
				return false;

			// on the ground again it is on its landing at 40, as high as that, or nowhere.
			if( up( 45, 170.0f, 0.0f, true ) != 40 || up( 39, 170.0f, 0.0f, true ) != -1 ||
			    up( 45, 170.0f, -floor_under - 1.0f, true ) != -1 || up( 45, 112.0f, 40.0f, true ) != -1 )
				return false;

			for( const std::int32_t entity : { runner_entity, bridge_entity } ) {
				game.m_in_way = entity;

				if( up( 30, 112.0f ) != -1 )
					return false;
			}

			game.m_in_way = -1;
			game.m_inside = runner_entity;

			return up( 30, 112.0f ) == -1;
		}

		// before a jump past a door: ours as the run's was, or not in the way.
		// a rate of 0 is a shut door's too, and says nothing; one still
		// opening as the run's was lets it by though it is in the way.
		bool test_takeoff_door( ) {
			run_t door;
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
				game_t       game;
				body_world_t world = game.world( );
				static bool  same;
				same              = one.m_same;
				game.m_inside     = one.m_inside;
				world.m_gate_open = []( void*, const demos::gate_change_t&, std::int32_t ) { return same; };

				if( flight_blocked( door.m_demo, door.m_demo.m_flights[ 0 ], world ) != one.m_reason )
					return false;
			}

			// a door that only began to open: the run's had been at it for 6 ticks as it
			// took its first step off the ground.
			run_t opening;
			opening.jump( );
			opening.door( { 118.0f, 0.0f, 40.0f }, 1, 15, 60 );
			opening.build( );

			for( const std::int32_t age : { 5, 6 } ) {
				game_t game;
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
				game_t shut;
				shut.m_gate   = false;
				shut.m_in_way = door_entity;
				shut.m_way_to = before;

				if( takeoff( opening, shut ) != body_reason_t::door )
					return false;
			}

			// a moving part it lands on must have come, though nothing is in the way.
			run_t part;
			part.jump( 77 );
			part.gate( "stairs", gate_kind_t::mover, 15, -1, { 118.0f, 0.0f, 40.0f }, 0, 77 );
			demos::gate_change_t moves{ };
			moves.m_tick   = 15;
			moves.m_kind   = gate_kind_t::mover;
			moves.m_prop   = prop_t::movement;
			moves.m_value  = 1;
			moves.m_entity = 77;
			copy_text( moves.m_name, sizeof( moves.m_name ), "stairs" );
			part.m_demo.m_gate_changes.push_back( moves );
			part.build( );
			game_t still;
			still.m_gate                           = false;
			const body_reason_t on_it              = takeoff( part, still );
			part.m_partner.m_grounds[ 2 ].m_entity = 0;
			part.build( );

			return on_it == body_reason_t::door && takeoff( part, still ) == body_reason_t::none;
		}

		// ---- choice ----------------------------------------------------------------------

		// on the ground a step or a jump that can't be made is stood before, in
		// the air one is a release.
		bool test_next_step( ) {
			const run_t run  = jump_through( 1, 15 );
			const auto  next = [ & ]( std::int32_t tick, game_t& game ) {
                return next_step( run.m_demo, tick, game.world( ) );
			};

			const auto is = []( const body_step_t& step, body_choice_t choice, body_reason_t reason ) {
				return step.m_choice == choice && step.m_reason == reason;
			};

			const std::int32_t last = run.m_demo.m_moments.back( ).m_tick;
			game_t             game;

			for( std::int32_t tick = -1; tick <= last; ++tick ) {
				if( !is( next( tick, game ), body_choice_t::go, body_reason_t::none ) )
					return false;
			}

			game.m_pair = false;

			if( !is( next( 19, game ), body_choice_t::go, body_reason_t::none ) ||
			    !is( next( 20, game ), body_choice_t::stand, body_reason_t::portals ) ||
			    !is( next( 25, game ), body_choice_t::go, body_reason_t::none ) ||
			    !is( next( 30, game ), body_choice_t::release, body_reason_t::portals ) )
				return false;

			game.m_pair   = true;
			game.m_in_way = runner_entity;

			return is( next( 5, game ), body_choice_t::stand, body_reason_t::runner ) &&
			       is( next( 25, game ), body_choice_t::release, body_reason_t::runner ) &&
			       is( next( last, game ), body_choice_t::go, body_reason_t::none );
		}

		// ---- the world record demos ------------------------------------------------------

		// a board demo and its run's other one, as Replay::load reads them, with
		// the body built.
		bool load_pair( const std::string& bytes, const std::string& other, const std::string& game, run_t& run ) {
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

			share_timer( theirs, other.size( ), demo );
			demos::map_io_t io;
			const bool      has_io = demos::read_map_io( demos::map_file( game, demo.m_map ), io );
			mark_trips( demo.m_moments, run.m_partner.m_trips, demo.m_gates );
			mark_trips( run.m_runner, demo.m_gates );
			build_links( demo, has_io ? &io : nullptr, &run.m_runner, &run.m_partner );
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

		body_world_t recorded_world( recorded_t& now ) {
			static const std::vector< body_entities_t > no_entities( 4096 );
			body_world_t                                world{ };
			world.m_context = &now;
			world.m_sweep   = []( void*, const vector_t&, const vector_t&, const vector_t&, const vector_t&,
                                const std::int32_t* only, std::size_t, std::int32_t, sweep_t& out ) {
                out.m_hit = !only;
                return true;
			};

			world.m_pair_serves = []( void* context, const demos::gate_t& entry, const demos::gate_t& exit ) {
				const std::int32_t tick = static_cast< recorded_t* >( context )->m_tick;
				return entry.m_open <= tick && exit.m_open <= tick;
			};

			world.m_carrier_serves = []( void* context, const demos::carrier_use_t& use ) {
				const recorded_t& now = *static_cast< recorded_t* >( context );
				return use.m_source < 0 || std::any_of(
				                               now.m_demo->m_gates.begin( ), now.m_demo->m_gates.end( ),
				                               [ & ]( const demos::gate_t& gate ) {
					                               return gate.m_kind == gate_kind_t::portal &&
					                                      gate.m_entity == use.m_source && gate.m_open <= now.m_tick;
				                               } );
			};

			world.m_gate_open = []( void* context, const demos::gate_change_t& state, std::int32_t age ) {
				return state.m_tick + age <= static_cast< recorded_t* >( context )->m_tick;
			};

			world.m_portal_near   = []( void*, const vector_t&, float ) { return false; };
			world.m_gate_entities = no_entities.data( );

			return world;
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

			bool        ok = true;
			std::size_t runs{ }, flights{ }, unknown{ }, trips{ };
			std::size_t verdicts[ 4 ][ 3 ]{ };

			for( const auto& entry : std::filesystem::directory_iterator( folder, error ) ) {
				const std::string name = entry.path( ).filename( ).string( );
				std::string       bytes, other;

				if( name.rfind( "board_", 0 ) != 0 || entry.path( ).extension( ) != ".dem" ||
				    !read_file( entry.path( ).string( ), bytes, 64u << 20 ) )
					continue;

				// the run's other demo is the next or the one before, by id.
				for( const int step : { 1, -1, 2, -2 } ) {
					run_t run;

					if( !read_file( folder + "/board_" + std::to_string( std::atoi( name.c_str( ) + 6 ) + step ) +
					                    ".dem",
					                other, 64u << 20 ) ||
					    !load_pair( bytes, other, game, run ) )
						continue;

					const replay_demo_t& demo = run.m_demo;
					++runs;
					recorded_t         now{ &demo, 0 };
					const body_world_t world = recorded_world( now );

					for( std::int32_t tick = demo.m_run_start + 1;
					     tick < static_cast< std::int32_t >( demo.m_on_ground.size( ) ); ++tick ) {
						now.m_tick                 = tick;
						const body_reason_t reason = step_blocked( demo, tick, world );
						if( reason != body_reason_t::none ) {
							std::printf( "    %s (%s): step %d is blocked, reason %d\n", name.c_str( ), demo.m_map,
							             tick, static_cast< int >( reason ) );
							ok = false;
						}
					}

					for( const flight_t& flight : demo.m_flights ) {
						if( flight.m_takeoff < demo.m_run_start )
							continue;

						++flights;

						for( std::size_t index = flight.m_first_item; index < flight.m_first_item + flight.m_item_count;
						     ++index )
							++verdicts[ static_cast< int >( demo.m_items[ index ].m_kind ) ]
							          [ static_cast< int >( demo.m_items[ index ].m_verdict ) ];

						now.m_tick          = flight.m_takeoff;
						body_world_t at     = world;
						at.m_runner.m_known = runner_place( demo.m_runner_moments, flight.m_takeoff,
						                                    at.m_runner.m_position );

						const body_reason_t reason = flight_blocked( demo, flight, at );
						if( reason != body_reason_t::none ) {
							std::printf( "    %s (%s): the jump at %d is blocked, reason %d\n", name.c_str( ),
							             demo.m_map, flight.m_takeoff, static_cast< int >( reason ) );
							ok = false;
						}
					}

					for( const body_item_t& item : demo.m_items ) {
						trips += item.m_kind == body_item_kind_t::trip && item.m_tick > demo.m_run_start;
						unknown += item.m_kind == body_item_kind_t::trip && item.m_tick > demo.m_run_start &&
						           item.m_gates[ 0 ] < 0;
					}

					break;
				}
			}

			std::printf(
			    "    partner body world records: %zu demos, %zu flights, %zu jumps of the path (%zu without portals)\n",
			    runs, flights, trips, unknown );
			constexpr const char* kinds[]{ "trip", "funnel", "floor", "gate" };

			for( std::size_t kind = 0; kind < 4; ++kind )
				std::printf( "      %s: %zu required, %zu trusted, %zu ignored\n", kinds[ kind ], verdicts[ kind ][ 0 ],
				             verdicts[ kind ][ 1 ], verdicts[ kind ][ 2 ] );

			return ok;
		}

		constexpr test_t tests[]{
		    { "partner body step portals", test_step_portals },
		    { "partner body step way", test_step_way },
		    { "partner body step runner", test_step_runner },
		    { "partner body door state", test_door_state },
		    { "partner body step floor", test_step_floor },
		    { "partner body step funnel", test_step_funnel },
		    { "partner body rest in a funnel", test_rest_funnel },
		    { "partner body flights", test_flights },
		    { "partner body verdicts", test_verdicts },
		    { "partner body takeoff", test_takeoff },
		    { "partner body takeoff runner", test_takeoff_runner },
		    { "partner body takeoff bridge", test_takeoff_bridge },
		    { "partner body takeoff on the way", test_takeoff_on_the_way },
		    { "partner body in time", test_in_time },
		    { "partner body step onto later", test_step_onto_later },
		    { "partner body takeoff moved", test_takeoff_moved },
		    { "partner body touch", test_touch },
		    { "partner body floor and take up", test_floor_and_take_up },
		    { "partner body takeoff door", test_takeoff_door },
		    { "partner body next step", test_next_step },
		    { "partner body world records", test_world_records },
		};
	}

	// the partner's body tests go here, in this file only.
	test_table_t partner_body_tests( ) noexcept {
		return make_table( tests );
	}
}
