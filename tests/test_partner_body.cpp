#include "demos/demo_robot_track.h"
#include "demos/demos.h"
#include "demos/map_io.h"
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
#include <vector>

// the partner's body (#1550, docs/partner-body-plan.md, Rules 1 and 3): the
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
				for( std::int32_t tick = m_demo.m_moments.empty( ) ? 0 : m_demo.m_moments.back( ).m_tick + 1; tick <= last; ++tick )
					m_demo.m_moments.push_back( { tick, { static_cast< float >( tick ) * 4.0f, 0.0f, height }, { }, { }, 0u, 0u, tick } );
			}
			// the runner at a place from a tick on, to the track's end.
			void runner_at( std::int32_t from, const vector_t& place ) {
				for( std::int32_t tick = from; tick <= m_demo.m_moments.back( ).m_tick; ++tick )
					m_runner.m_moments.push_back( { tick, place, { }, false } );
			}
			void gate( const char* name, gate_kind_t kind, std::int32_t open, std::int32_t close, const vector_t& at, std::int32_t owner = 0, std::int32_t entity = 0 ) {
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
			// ground at 40.
			void jump( std::int32_t ground = 0 ) {
				walk( 20 );
				walk( 39, 40.0f );
				walk( 60 );
				m_partner.m_grounds.push_back( { 21, -1 } );
				m_partner.m_grounds.push_back( { 40, ground } );
			}
			void build( ) {
				build_body( m_demo, m_partner, &m_runner );
			}
		};

		// ---- a game ---------------------------------------------------------------------

		// what the rules are told, and what they asked.
		struct game_t {
			bool         m_floor{ true };
			bool         m_pair{ true };
			bool         m_carrier{ true };
			bool         m_gate{ true };
			bool         m_portal{ };
			std::int32_t m_power{ -1 };
			std::int32_t m_in_way{ -1 };  // the entity a sweep of the body hits
			bool         m_in_it{ };      // it starts in it

			std::int32_t                m_owner{ };  // the pair asked about
			std::vector< std::int32_t > m_only;
			vector_t                    m_mins{ };
			vector_t                    m_maxs{ };
			int                         m_sweeps{ };
			int                         m_floors{ };

			std::int32_t    m_runner{ runner_entity };
			std::int32_t    m_bridge{ bridge_entity };
			std::int32_t    m_door{ door_entity };
			body_entities_t m_door_entities{ &m_door, 1 };

			body_world_t world( ) {
				body_world_t world{ };
				world.m_context = this;
				world.m_sweep   = []( void* context, const vector_t& from, const vector_t& to, const vector_t& mins, const vector_t& maxs, const std::int32_t* only, std::size_t count,
                                    std::int32_t skip, sweep_t& out ) {
                    game_t& game = *static_cast< game_t* >( context );
                    if( !only ) {
                        ++game.m_floors;
                        out.m_hit = game.m_floor && skip == partner_entity && from.m_z - to.m_z == floor_up + floor_down;
                        return true;
                    }
                    ++game.m_sweeps;
                    game.m_only.assign( only, only + count );
                    game.m_mins       = mins;
                    game.m_maxs       = maxs;
                    out.m_hit         = std::find( only, only + count, game.m_in_way ) != only + count;
                    out.m_start_solid = out.m_hit && game.m_in_it;
                    out.m_entity      = out.m_hit ? game.m_in_way : -1;
                    return true;
				};
				world.m_pair_serves = []( void* context, const demos::gate_t& entry, const demos::gate_t& exit ) {
					game_t& game = *static_cast< game_t* >( context );
					game.m_owner = entry.m_owner == exit.m_owner ? entry.m_owner : 0;
					return game.m_pair;
				};
				world.m_carrier_serves = []( void* context, const demos::carrier_use_t& ) {
					return static_cast< game_t* >( context )->m_carrier;
				};
				world.m_gate_open = []( void* context, const demos::gate_change_t& state ) {
					return static_cast< game_t* >( context )->m_gate && state.m_value == 1;
				};
				world.m_paint = []( void* context, const vector_t&, std::int32_t& power ) {
					power = static_cast< game_t* >( context )->m_power;
					return power >= 0;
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
			body_world_t world        = game.world( );
			world.m_runner.m_position = run.m_demo.m_flights[ 0 ].m_runner;
			world.m_runner.m_position.m_x += away;
			return flight_blocked( run.m_demo, run.m_demo.m_flights[ 0 ], world );
		}

		// the run has one flight with one item, and its verdict.
		bool verdict_is( const run_t& run, body_item_kind_t kind, body_verdict_t verdict ) {
			const replay_demo_t& demo = run.m_demo;
			const bool           ok   = demo.m_flights.size( ) == 1 && demo.m_flights[ 0 ].m_item_count == 1 && demo.m_items[ demo.m_flights[ 0 ].m_first_item ].m_kind == kind &&
			                demo.m_items[ demo.m_flights[ 0 ].m_first_item ].m_verdict == verdict;
			if( !ok )
				std::printf( "    verdict: wanted item %d with verdict %d, %zu flights, %zu items\n", static_cast< int >( kind ), static_cast< int >( verdict ), demo.m_flights.size( ),
				             demo.m_items.size( ) );
			return ok;
		}

		// ---- Rule 1 ----------------------------------------------------------------------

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
				if( step( run, 11, game ) != body_reason_t::portals || step( run, 10, game ) != body_reason_t::none || step( run, 12, game ) != body_reason_t::none )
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
			if( step( run, 50, game ) != body_reason_t::none || game.m_sweeps != 1 || game.m_floors != 0 || game.m_mins.m_x != -body_half || game.m_mins.m_z != body_lift ||
			    game.m_maxs.m_y != body_half || game.m_maxs.m_z != body_top )
				return false;
			game.m_in_way = runner_entity;
			if( step( run, 50, game ) != body_reason_t::runner )
				return false;
			body_world_t apart_robots      = game.world( );
			apart_robots.m_players_collide = false;
			if( step_blocked( run.m_demo, 50, apart_robots ) != body_reason_t::none )
				return false;
			// what it is in already doesn't hold it.
			game.m_in_it = true;
			if( step( run, 50, game ) != body_reason_t::none )
				return false;
			game.m_in_it  = false;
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

			// partly in a portal, nothing is swept.
			const int sweeps = game.m_sweeps;
			game.m_portal    = true;
			if( step( run, 50, game ) != body_reason_t::none || game.m_sweeps != sweeps )
				return false;

			run.m_demo.m_runner_states = { { 0, 0.0f, true, true } };
			game.m_portal              = false;
			return step( run, 50, game ) == body_reason_t::door && game.m_maxs.m_z == body_top_ducked;
		}

		// more blockers than one sweep holds: all are swept.
		bool test_step_many( ) {
			run_t run;
			run.walk( 10 );
			run.build( );
			std::vector< std::int32_t > bridges( 300 );
			for( std::size_t index = 0; index < bridges.size( ); ++index )
				bridges[ index ] = 100 + static_cast< std::int32_t >( index );
			for( const std::int32_t in_way : { 100, 250, 399 } ) {
				game_t game;
				game.m_in_way      = in_way;
				body_world_t world = game.world( );
				world.m_bridges    = { bridges.data( ), bridges.size( ) };
				if( step_blocked( run.m_demo, 5, world ) != body_reason_t::bridge )
					return false;
			}
			return true;
		}

		bool test_step_floor( ) {
			// on the world, on a bridge (or the runner) from 10, on the world again from 20.
			for( const std::int32_t under : { bridge_entity, runner_entity } ) {
				run_t run;
				run.walk( 30 );
				run.m_partner.m_grounds.push_back( { 10, under } );
				run.m_partner.m_grounds.push_back( { 20, 0 } );
				run.build( );
				game_t game;
				game.m_floor = false;
				if( step( run, 9, game ) != body_reason_t::none || step( run, 20, game ) != body_reason_t::none || game.m_floors != 0 )
					return false;
				if( step( run, 10, game ) != body_reason_t::floor || step( run, 19, game ) != body_reason_t::floor || game.m_floors != 2 )
					return false;
				game.m_floor = true;
				if( step( run, 15, game ) != body_reason_t::none )
					return false;
			}
			return true;
		}

		bool test_step_funnel_and_gel( ) {
			run_t run;
			run.walk( 30 );
			run.m_demo.m_carriers.push_back( { 10, 20, partner_entity, demos::carrier_kind_t::funnel, 60, 61, -1 } );
			link_t gel{ };
			gel.m_kind  = link_kind_t::gel;
			gel.m_used  = 25;
			gel.m_power = speed_gel;
			run.m_demo.m_links.push_back( gel );
			run.build( );
			game_t game;
			game.m_power = speed_gel;
			if( step( run, 10, game ) != body_reason_t::none || step( run, 25, game ) != body_reason_t::none )
				return false;
			game.m_carrier = false;
			game.m_power   = bounce_gel;
			return step( run, 9, game ) == body_reason_t::none && step( run, 10, game ) == body_reason_t::funnel && step( run, 19, game ) == body_reason_t::funnel &&
			       step( run, 20, game ) == body_reason_t::none && step( run, 24, game ) == body_reason_t::none && step( run, 25, game ) == body_reason_t::gel;
		}

		// ---- flights ----------------------------------------------------------------------

		bool test_flights( ) {
			// a jump and a funnel ride out of it: one flight. the velocity at a
			// moment is of the moments either side, so it rises from 20 on.
			run_t run;
			run.jump( );
			run.m_demo.m_carriers.push_back( { 25, 35, partner_entity, demos::carrier_kind_t::funnel, 60, 61, -1 } );
			run.build( );
			const std::vector< flight_t >& flights = run.m_demo.m_flights;
			if( flights.size( ) != 1 || flights[ 0 ].m_takeoff != 19 || flights[ 0 ].m_landing != 40 || run.m_demo.m_on_ground.size( ) != 61 || !verdict_is( run, body_item_kind_t::funnel, body_verdict_t::required ) )
				return false;

			// a guest's ground goes to nothing up to a packet late: its rise says it.
			run_t late;
			late.jump( );
			late.m_partner.m_grounds[ 1 ].m_tick = 23;
			for( std::size_t index = 21; index < 40; ++index )
				late.m_demo.m_moments[ index ].m_position.m_z = 5.0f * static_cast< float >( index - 20 );
			late.build( );
			if( late.m_demo.m_flights.size( ) != 1 || late.m_demo.m_flights[ 0 ].m_takeoff != 19 )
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
			ends.m_partner.m_grounds = { { 0, -1 }, { 5, 0 }, { 25, -1 } };
			ends.build( );
			return ends.m_demo.m_flights.size( ) == 1 && ends.m_demo.m_flights[ 0 ].m_takeoff == 24 && ends.m_demo.m_flights[ 0 ].m_landing == -1;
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
			} else if( made >= 0 ) {
				run.gate( "projector", gate_kind_t::projector, made, -1, { }, 0, 61 );
			}
			run.m_demo.m_carriers.push_back( { 40, -1, partner_entity, demos::carrier_kind_t::bridge, bridge_entity, 61, source } );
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

		bool test_verdicts( ) {
			using kind_t    = body_item_kind_t;
			using verdict_t = body_verdict_t;
			// placed before the takeoff (19) or after it; its own after it is its own business.
			if( !verdict_is( jump_through( 1, 15 ), kind_t::trip, verdict_t::required ) || !verdict_is( jump_through( 1, 25 ), kind_t::trip, verdict_t::trusted ) ||
			    !verdict_is( jump_through( 2, 15 ), kind_t::trip, verdict_t::required ) || !verdict_is( jump_through( 2, 25 ), kind_t::trip, verdict_t::ignored ) )
				return false;
			if( !verdict_is( jump_onto( 70, 15 ), kind_t::floor, verdict_t::required ) || !verdict_is( jump_onto( 70, 25 ), kind_t::floor, verdict_t::trusted ) ||
			    !verdict_is( jump_onto( -1, -1 ), kind_t::floor, verdict_t::required ) || !verdict_is( jump_onto( -1, 25 ), kind_t::floor, verdict_t::trusted ) )
				return false;
			if( !verdict_is( jump_onto_runner( 30.0f, 30 ), kind_t::floor, verdict_t::required ) || !verdict_is( jump_onto_runner( 200.0f, 30 ), kind_t::floor, verdict_t::trusted ) )
				return false;

			// onto a lift or a cube.
			run_t lift;
			lift.jump( 99 );
			lift.build( );
			if( !verdict_is( lift, kind_t::floor, verdict_t::ignored ) )
				return false;

			run_t  gel;
			link_t move{ };
			move.m_kind = link_kind_t::gel;
			move.m_used = 21;
			gel.jump( );
			gel.m_demo.m_links.push_back( move );
			gel.build( );
			if( !verdict_is( gel, kind_t::gel, verdict_t::required ) )
				return false;

			// past a door (at 30) that opened before the takeoff, or after it.
			for( const std::int32_t open : { 15, 25 } ) {
				run_t door;
				door.jump( );
				door.door( { 118.0f, 0.0f, 40.0f }, 1, open, 60 );
				door.build( );
				if( !verdict_is( door, kind_t::gate, open == 15 ? verdict_t::required : verdict_t::ignored ) )
					return false;
			}

			// what the recording can't describe: no portals there, or no runner at the takeoff.
			run_t bare = jump_through( 1, 25 );
			bare.m_demo.m_gates.clear( );
			bare.build( );
			run_t unseen = jump_through( 1, 25 );
			unseen.m_runner.m_moments.clear( );
			unseen.build( );
			return verdict_is( bare, kind_t::trip, verdict_t::ignored ) && verdict_is( unseen, kind_t::trip, verdict_t::ignored );
		}

		bool test_takeoff( ) {
			game_t none;
			none.m_floor = none.m_pair = none.m_carrier = none.m_gate = false;

			game_t      all;
			const run_t required = jump_through( 1, 15 ), trusted = jump_through( 1, 25 );
			if( takeoff( required, all ) != body_reason_t::none || takeoff( required, none ) != body_reason_t::portals )
				return false;
			// in place, or not: at most ready_reach from the run's runner.
			if( takeoff( trusted, none, ready_reach ) != body_reason_t::none || takeoff( trusted, none, ready_reach + 1.0f ) != body_reason_t::ready ||
			    takeoff( trusted, all, 1000.0f ) != body_reason_t::none )
				return false;
			if( takeoff( jump_through( 2, 25 ), none, 1000.0f ) != body_reason_t::none )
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
			return takeoff( door, all ) == body_reason_t::none && takeoff( door, none ) == body_reason_t::door && takeoff( funnel, none ) == body_reason_t::funnel &&
			       takeoff( jump_onto( 70, 15 ), none ) == body_reason_t::floor;
		}

		// ---- the world record demos ------------------------------------------------------

		// a board demo and its run's other one, as Replay::load reads them, with
		// the body built.
		bool load_pair( const std::string& bytes, const std::string& other, const std::string& game, run_t& run ) {
			const auto*   data   = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );
			const auto*   theirs = reinterpret_cast< const std::uint8_t* >( other.data( ) );
			const robot_t robot  = demos::recorded_robot( data, bytes.size( ) );
			replay_demo_t demo;
			if( !read_replay( data, bytes.size( ), robot == robot_t::orange ? 1 : 0, 0, demo ) || !demos::read_robot_track( data, bytes.size( ), robot, run.m_partner ) ||
			    !share_gates( theirs, other.size( ), demo ) ||
			    !demos::read_robot_track( theirs, other.size( ), robot == robot_t::blue ? robot_t::orange : robot_t::blue, run.m_runner ) )
				return false;
			share_timer( theirs, other.size( ), demo );
			demos::map_io_t io;
			const bool      has_io = demos::read_map_io( demos::map_file( game, demo.m_map ), io );
			mark_trips( demo.m_moments, run.m_partner.m_trips );
			build_links( demo, nullptr, has_io ? &io : nullptr, &run.m_runner, &run.m_partner );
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
			world.m_sweep   = []( void*, const vector_t&, const vector_t&, const vector_t&, const vector_t&, const std::int32_t* only, std::size_t, std::int32_t, sweep_t& out ) {
                out.m_hit = !only;
                return true;
			};
			world.m_pair_serves = []( void* context, const demos::gate_t& entry, const demos::gate_t& exit ) {
				const std::int32_t tick = static_cast< recorded_t* >( context )->m_tick;
				return entry.m_open <= tick && exit.m_open <= tick;
			};
			world.m_carrier_serves = []( void* context, const demos::carrier_use_t& use ) {
				const recorded_t& now = *static_cast< recorded_t* >( context );
				return use.m_source < 0 || std::any_of( now.m_demo->m_gates.begin( ), now.m_demo->m_gates.end( ), [ & ]( const demos::gate_t& gate ) { return gate.m_kind == gate_kind_t::portal && gate.m_entity == use.m_source && gate.m_open <= now.m_tick; } );
			};
			world.m_gate_open = []( void* context, const demos::gate_change_t& state ) {
				return state.m_tick <= static_cast< recorded_t* >( context )->m_tick;
			};
			world.m_paint = []( void* context, const vector_t& place, std::int32_t& power ) {
				for( const link_t& link : static_cast< recorded_t* >( context )->m_demo->m_links ) {
					if( link.m_kind == link_kind_t::gel && apart( link.m_place, place ) == 0.0f )
						power = link.m_power;
				}
				return true;
			};
			world.m_portal_near = []( void*, const vector_t&, float ) {
				return false;
			};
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
			std::size_t verdicts[ 5 ][ 3 ]{ };
			for( const auto& entry : std::filesystem::directory_iterator( folder, error ) ) {
				const std::string name = entry.path( ).filename( ).string( );
				std::string       bytes, other;
				if( name.rfind( "board_", 0 ) != 0 || entry.path( ).extension( ) != ".dem" || !read_file( entry.path( ).string( ), bytes, 64u << 20 ) )
					continue;
				// the run's other demo is the next or the one before, by id.
				for( const int step : { 1, -1, 2, -2 } ) {
					run_t run;
					if( !read_file( folder + "/board_" + std::to_string( std::atoi( name.c_str( ) + 6 ) + step ) + ".dem", other, 64u << 20 ) || !load_pair( bytes, other, game, run ) )
						continue;
					const replay_demo_t& demo = run.m_demo;
					++runs;
					recorded_t         now{ &demo, 0 };
					const body_world_t world = recorded_world( now );
					for( std::int32_t tick = demo.m_run_start + 1; tick < static_cast< std::int32_t >( demo.m_on_ground.size( ) ); ++tick ) {
						now.m_tick                 = tick;
						const body_reason_t reason = step_blocked( demo, tick, world );
						if( reason != body_reason_t::none ) {
							std::printf( "    %s (%s): step %d is blocked, reason %d\n", name.c_str( ), demo.m_map, tick, static_cast< int >( reason ) );
							ok = false;
						}
					}
					for( const flight_t& flight : demo.m_flights ) {
						if( flight.m_takeoff < demo.m_run_start )
							continue;
						++flights;
						for( std::size_t index = flight.m_first_item; index < flight.m_first_item + flight.m_item_count; ++index )
							++verdicts[ static_cast< int >( demo.m_items[ index ].m_kind ) ][ static_cast< int >( demo.m_items[ index ].m_verdict ) ];
						now.m_tick                 = flight.m_takeoff;
						body_world_t at            = world;
						at.m_runner.m_known        = true;
						at.m_runner.m_position     = flight.m_runner;
						const body_reason_t reason = flight_blocked( demo, flight, at );
						if( reason != body_reason_t::none ) {
							std::printf( "    %s (%s): the jump at %d is blocked, reason %d\n", name.c_str( ), demo.m_map, flight.m_takeoff, static_cast< int >( reason ) );
							ok = false;
						}
					}
					for( const body_item_t& item : demo.m_items ) {
						trips += item.m_kind == body_item_kind_t::trip && item.m_tick > demo.m_run_start;
						unknown += item.m_kind == body_item_kind_t::trip && item.m_tick > demo.m_run_start && item.m_gates[ 0 ] < 0;
					}
					break;
				}
			}
			std::printf( "    partner body world records: %zu demos, %zu flights, %zu jumps of the path (%zu without portals)\n", runs, flights, trips, unknown );
			constexpr const char* kinds[]{ "trip", "funnel", "floor", "gel", "gate" };
			for( std::size_t kind = 0; kind < 5; ++kind )
				std::printf( "      %s: %zu required, %zu trusted, %zu ignored\n", kinds[ kind ], verdicts[ kind ][ 0 ], verdicts[ kind ][ 1 ], verdicts[ kind ][ 2 ] );
			return ok;
		}

		constexpr test_t tests[]{
		    { "partner body step portals", test_step_portals },
		    { "partner body step way", test_step_way },
		    { "partner body step many", test_step_many },
		    { "partner body step floor", test_step_floor },
		    { "partner body step funnel and gel", test_step_funnel_and_gel },
		    { "partner body flights", test_flights },
		    { "partner body verdicts", test_verdicts },
		    { "partner body takeoff", test_takeoff },
		    { "partner body world records", test_world_records },
		};
	}

	// the partner's body tests go here, in this file only.
	test_table_t partner_body_tests( ) noexcept {
		return make_table( tests );
	}
}
