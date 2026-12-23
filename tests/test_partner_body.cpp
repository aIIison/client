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

// the partner's body (docs/recorded_partner.md, "The partner's body"): the
// rules on tracks made here in a game made here, then the world record demos
// in the world they were recorded in.
namespace p2sr::tests {
	namespace {
		using demos::gate_kind_t;
		using recorded_partner::apart;
		using recorded_partner::body_choice_t;
		using recorded_partner::body_entities_t;
		using recorded_partner::body_half;
		using recorded_partner::body_item_kind_t;
		using recorded_partner::body_item_t;
		using recorded_partner::body_lift;
		using recorded_partner::body_reason_t;
		using recorded_partner::body_step_t;
		using recorded_partner::body_top;
		using recorded_partner::body_top_ducked;
		using recorded_partner::body_verdict_t;
		using recorded_partner::body_world_t;
		using recorded_partner::build_body;
		using recorded_partner::build_links;
		using recorded_partner::due_tick;
		using recorded_partner::flight_blocked;
		using recorded_partner::flight_t;
		using recorded_partner::floor_over;
		using recorded_partner::floor_there;
		using recorded_partner::floor_under;
		using recorded_partner::grounded;
		using recorded_partner::in_time;
		using recorded_partner::jump_reach;
		using recorded_partner::mark_trips;
		using recorded_partner::next_step;
		using recorded_partner::outcome_kind_t;
		using recorded_partner::outcome_late;
		using recorded_partner::partner_outcome_t;
		using recorded_partner::portal_zone;
		using recorded_partner::read_replay;
		using recorded_partner::ready_reach;
		using recorded_partner::replay_demo_t;
		using recorded_partner::rests_at;
		using recorded_partner::runner_place;
		using recorded_partner::share_gates;
		using recorded_partner::share_timer;
		using recorded_partner::step_blocked;
		using recorded_partner::takes_up;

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

			// a sweep down for the floor: what a hull of this width finds under the partner.
			void sweep_floor( const vector_t& from, const vector_t& to, const vector_t& maxs, std::int32_t skip,
			                  sweep_t& out ) {
				++m_floors;
				m_floor_depth     = from.m_z - to.m_z;
				out.m_start_solid = maxs.m_x >= m_floor_solid;
				out.m_hit = out.m_start_solid || ( m_floor && maxs.m_x > m_floor_missed && skip == partner_entity &&
				                                   m_floor_depth >= floor_over + floor_under + m_floor_rise );
			}

			static bool sweep( void* context, const vector_t& from, const vector_t& to, const vector_t& mins,
			                   const vector_t& maxs, const std::int32_t* only, std::size_t count, std::int32_t skip,
			                   sweep_t& out ) {
				game_t& game = *static_cast< game_t* >( context );

				// a sweep against anything is the one for the floor.
				if( !only ) {
					game.sweep_floor( from, to, maxs, skip, out );
					return true;
				}

				// note the hull the rules asked with.
				if( only[ 0 ] == runner_entity ) {
					game.m_runner_mins  = mins;
					game.m_runner_moved = apart( from, to );
				}

				// one against doors and bridges.
				else {
					++game.m_sweeps;
					game.m_mins = mins;
					game.m_maxs = maxs;
				}

				// hit what the test put inside the body or in its way, when it is swept.
				const std::int32_t* end = only + count;

				out.m_start_solid = std::find( only, end, game.m_inside ) != end;
				out.m_hit         = out.m_start_solid ||
				            ( from.m_x < game.m_way_to && std::find( only, end, game.m_in_way ) != end );

				return true;
			}

			static bool pair_serves( void* context, const demos::gate_t& entry, const demos::gate_t& exit ) {
				game_t& game = *static_cast< game_t* >( context );
				game.m_owner = entry.m_owner == exit.m_owner ? entry.m_owner : 0;

				return game.m_pair && exit.m_open < game.m_pair_until;
			}

			static bool carrier_serves( void* context, const demos::carrier_use_t& ) {
				return static_cast< game_t* >( context )->m_carrier;
			}

			static bool gate_open( void* context, const demos::gate_change_t& state, std::int32_t age ) {
				game_t& game = *static_cast< game_t* >( context );
				return game.m_gate && state.m_value == 1 && game.m_gate_age >= age;
			}

			static bool portal_near( void* context, const vector_t&, float reach ) {
				return static_cast< game_t* >( context )->m_portal && reach == portal_zone;
			}

			body_world_t world( ) {
				body_world_t world{ };
				world.m_context         = this;
				world.m_sweep           = sweep;
				world.m_pair_serves     = pair_serves;
				world.m_carrier_serves  = carrier_serves;
				world.m_gate_open       = gate_open;
				world.m_portal_near     = portal_near;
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
				const run_t run = through_portals( owner );
				game_t      game;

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
			run_t run = through_portals( 1 );
			run.m_demo.m_gates.clear( );
			run.build( );
			game_t game;
			game.m_pair = false;

			return step( run, 11, game ) == body_reason_t::none && game.m_sweeps == 0;
		}

		// the runner in the way of a step holds it, unless the robots don't block each other.
		bool runner_holds_step( const run_t& run, game_t& game ) {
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
		bool starting_inside_is_free( const run_t& run ) {
			for( const std::int32_t inside : { runner_entity, bridge_entity, door_entity } ) {
				game_t in;
				in.m_gate   = false;
				in.m_inside = inside;

				if( step( run, 50, in ) != body_reason_t::none )
					return false;
			}

			// in the door, with a bridge in the way.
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

			return step( run, 50, leaf ) == body_reason_t::door;
		}

		// the door holds it only while the recording had it open and ours isn't as far.
		bool door_holds_step( const run_t& run, game_t& game ) {
			// shut before and after, it says nothing.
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

			return true;
		}

		bool test_step_way( ) {
			// past a door in the middle of its open state, from 30 to 70: at 50.
			run_t run;
			run.walk( 100 );
			run.door( { 198.0f, 0.0f, 20.0f }, 1, 30, 70 );
			run.build( );

			// nothing in the way: the step is free, swept with the body's hulls and without a floor check.
			game_t game;
			game.m_gate = false;

			if( step( run, 50, game ) != body_reason_t::none || game.m_sweeps != 2 || game.m_floors != 0 ||
			    game.m_mins.m_x != -body_half || game.m_mins.m_z != body_lift || game.m_maxs.m_y != body_half ||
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
				world.m_sweep             = sweep_runner_ahead;

				if( step_blocked( flies.m_demo, one.m_tick, world ) != one.m_reason )
					return false;
			}

			// where the run's partner landed on the runner, the landing step is swept from over its feet.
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
			// walking straight on, or standing 30 ticks at the shut door first.
			for( const std::int32_t waits : { 0, 30 } ) {
				run_t run;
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

		// on a bridge (or the runner) from 10, on the world again from 20, or up to a packet earlier.
		bool floor_is_checked_on( std::int32_t under ) {
			run_t run;
			run.walk( 30 );
			run.m_partner.m_grounds.push_back( { 11, under } );
			run.m_partner.m_grounds.push_back( { 21, 0 } );
			run.build( );
			game_t game;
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
			run_t      run;
			run.jump( bridge_entity );

			if( bridge )
				run.m_demo.m_carriers.push_back(
				    { 30, 60, partner_entity, demos::carrier_kind_t::bridge, -1, -1, source } );

			run.build( );
			game_t game;
			game.m_floor = false;

			return step( run, 43, game ) == ( source == -1 ? body_reason_t::floor : body_reason_t::none ) &&
			       step( run, 44, game ) == ( source == 5 ? body_reason_t::none : body_reason_t::floor ) &&
			       game.m_floor_depth == floor_over + ( bridge ? floor_under : floor_over );
		}

		// one that takes it up is looked for under the place it leaves, one that
		// takes it down under the next (Propulsion Retrieval's plates at 884).
		bool floor_moves_with( float rise ) {
			run_t run;
			run.walk( 30 );
			run.m_partner.m_grounds.push_back( { 11, bridge_entity } );

			for( demos::demo_moment_t& moment : run.m_demo.m_moments )
				moment.m_position.m_z = rise * static_cast< float >( moment.m_tick );

			run.build( );
			game_t game;
			game.m_floor_rise = std::max( rise, 0.0f );

			return step( run, 15, game ) == body_reason_t::none;
		}

		// in a portal it stands on what is at the pair's other end: the floor
		// is there when ours is under it, or the pair is.
		bool floor_is_through_portal( ) {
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

		bool test_step_floor( ) {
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

			// a floor going up, and one going down.
			for( const float rise : { 12.0f, -12.0f } ) {
				if( !floor_moves_with( rise ) )
					return false;
			}

			return floor_is_through_portal( );
		}

		bool test_step_funnel( ) {
			// in a funnel from tick 10 to 20.
			run_t run;
			run.walk( 30 );
			run.m_demo.m_carriers.push_back( { 10, 20, partner_entity, demos::carrier_kind_t::funnel, 60, 61, -1 } );
			run.build( );
			game_t game;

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
		run_t funnel_rest_run( ) {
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

			// in the air in a funnel from 22.
			run.m_partner.m_grounds.push_back( { 22, -1 } );
			run.m_partner.m_funnels.push_back( { 22, 60 } );
			run.m_demo.m_carriers.push_back( { 21, 50, partner_entity, demos::carrier_kind_t::funnel, 60, 61, -1 } );

			// its keys, and its track with the crouch.
			for( std::int32_t tick = 0; tick <= 60; ++tick ) {
				demos::demo_usercmd_t command{ };
				command.m_tick              = tick;
				command.m_command.m_buttons = tick < 45 ? 0u : button_duck;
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

		// the tick a portal is due, when its shot was made at made and missed.
		std::int32_t due_after_shot( partner_outcome_t shot, std::int32_t made ) {
			shot.m_shot = made;
			return due_tick( shot );
		}

		bool test_rest_funnel( ) {
			const run_t run = funnel_rest_run( );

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
			run_t run;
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

			// from that tick on it is under the landing.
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

			// the plate hangs on 98, on 97: another part moves at 5, its own from then to 38.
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
			run_t late                         = jump_onto( 70, 15 );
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
			run_t lift;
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
					run_t door;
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
			run_t bare = jump_through( 1, 25 );
			bare.m_demo.m_gates.clear( );
			bare.build( );
			run_t unseen = jump_through( 1, 25 );
			unseen.m_runner.m_moments.clear( );
			unseen.build( );

			return verdict_is( bare, kind_t::trip, verdict_t::ignored ) &&
			       verdict_is( unseen, kind_t::trip, verdict_t::ignored );
		}

		// leaves the game nothing of what a jump could need, and the body in a door. it is
		// changed in place: a returned copy's door entities would point into the original.
		void empty_game( game_t& game ) {
			game.m_floor = game.m_pair = game.m_carrier = game.m_gate = false;
			game.m_inside                                             = door_entity;
		}

		// a plate its moving part has yet to bring: on its way as long as the
		// run's was, it will be there; else the runner has to be in place.
		bool takeoff_waits_for_plate( ) {
			game_t none;
			empty_game( none );

			game_t moving     = none;
			moving.m_gate     = true;
			moving.m_gate_age = 6;

			const run_t before = jump_onto_plate( 15 ), after = jump_onto_plate( 25 );
			if( takeoff( before, none ) != body_reason_t::floor || takeoff( before, moving ) != body_reason_t::none ||
			    takeoff( after, none, 0.0f ) != body_reason_t::none ||
			    takeoff( after, none, 1000.0f ) != body_reason_t::ready ||
			    takeoff( after, moving, 1000.0f ) != body_reason_t::none )
				return false;

			// one tick less on its way is not enough.
			moving.m_gate_age = 5;

			return takeoff( before, moving ) == body_reason_t::floor;
		}

		// each kind's own reason.
		bool takeoff_reasons_by_kind( ) {
			game_t all, none;
			empty_game( none );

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

		// where the run's runner is around tick 25: on the way, at its place, and past it.
		float placing_x( std::int32_t tick ) {
			if( tick < 24 )
				return 500.0f;

			return tick < 27 ? 1000.0f : 1500.0f;
		}

		bool test_takeoff( ) {
			// what was there at the run's takeoff has to be there.
			game_t all, none;
			empty_game( none );

			const run_t required = jump_through( 1, 15 ), trusted = jump_through( 1, 25 );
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
			run_t runs = jump_through( 1, 25 );
			for( demos::track_moment_t& moment : runs.m_demo.m_runner_moments )
				moment.m_position.m_x = placing_x( moment.m_tick );

			if( takeoff( runs, none, 500.0f ) != body_reason_t::none ||
			    takeoff( runs, none, 1000.0f ) != body_reason_t::ready ||
			    takeoff( runs, none, 0.0f ) != body_reason_t::none )
				return false;

			// the plate.
			if( !takeoff_waits_for_plate( ) )
				return false;

			// it goes through 6 ticks after they placed it: they are less than that behind.
			for( demos::track_moment_t& moment : runs.m_demo.m_runner_moments )
				moment.m_position.m_x = 500.0f + 20.0f * static_cast< float >( moment.m_tick );

			if( takeoff( runs, none, 20.0f * 16.0f ) != body_reason_t::none ||
			    takeoff( runs, none, 20.0f * 15.0f ) != body_reason_t::ready )
				return false;

			return takeoff_reasons_by_kind( );
		}

		// a step's verdict with the runner away from x 500, this many commands behind the run.
		body_reason_t step_behind( const run_t& run, game_t& game, std::int32_t tick, float away, std::int32_t behind,
		                           bool trusts = true ) {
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
			game_t none;
			none.m_floor = none.m_pair = none.m_carrier = false;
			const auto at = [ & ]( const run_t& run, std::int32_t tick, float away, std::int32_t behind,
			                       bool trusts = true ) {
				return step_behind( run, none, tick, away, behind, trusts );
			};

			// a bridge and a pair that come as it lands on or goes into them.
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
			// the pair that was there from 22 to 25 gets an item before the later one.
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

		// the flight's verdict with the runner standing at x.
		body_reason_t jump_from( const run_t& run, game_t& game, float x ) {
			body_world_t world        = game.world( );
			world.m_runner.m_position = { x, 0.0f, 0.0f };

			return flight_blocked( run.m_demo, run.m_demo.m_flights[ 0 ], world );
		}

		// it goes through a pair first that the runner made for this jump and moves in
		// it: with that one there it jumps, wherever they shoot from (Vertical Flings).
		bool test_takeoff_moved( ) {
			const run_t run = moved_jump( );
			game_t      game;
			const auto  jumps = [ & ]( float x ) { return jump_from( run, game, x ); };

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
		bool jumps_on_the_way( const run_t& run, float x, float y, float speed ) {
			game_t game;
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
			run_t run = jump_through( 1, 25 );
			for( demos::track_moment_t& moment : run.m_demo.m_runner_moments )
				moment.m_position.m_x = 500.0f + 10.0f * static_cast< float >( std::min( moment.m_tick, 15 ) );

			const auto jumps = [ & ]( float x, float y, float speed ) { return jumps_on_the_way( run, x, y, speed ); };

			// a little short of where the run's waited is there; 90 short isn't, 90 beside it is.
			return jumps( 630.0f, 0.0f, 0.0f ) && !jumps( 560.0f, 0.0f, 0.0f ) && !jumps( 560.0f, 0.0f, 600.0f ) &&
			       jumps( 650.0f, 90.0f, 600.0f );
		}

		// whether it jumps with the runner in its way, standing or moving as given.
		bool jumps_past( const run_t& run, const player_state_t& runner, bool collide ) {
			game_t game;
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
			run_t run;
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
		int jump_past_bridge( run_t& run, std::int32_t until, std::int32_t late, bool up ) {
			run.m_demo.m_bridges = { { 5, until, 61, 70, { 152.0f, -64.0f, 50.0f }, { 160.0f, 64.0f, 51.0f } } };
			game_t game;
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
			run_t run;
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
			run_t run;
			run.jump( );

			// the partner is 40 units before the runner at 30, a width and robots_touch.
			run.runner_at( 0, { 160.0f, 0.0f, 0.0f } );
			run.build( );
			game_t game;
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
			const run_t run = jump_onto( -1, -1 );
			game_t      game;

			if( !floor_there( run.m_demo, 45, game.world( ) ) )
				return false;

			game.m_floor = false;

			if( floor_there( run.m_demo, 45, game.world( ) ) || !floor_there( run.m_demo, 10, game.world( ) ) )
				return false;

			// leaving the bridge again, its takeoff asks for no floor.
			run_t off = jump_onto( -1, -1 );
			off.m_partner.m_grounds.push_back( { 50, -1 } );
			off.build( );

			const std::int32_t leaves = off.m_demo.m_flights.back( ).m_takeoff;
			if( leaves < 45 || floor_there( off.m_demo, leaves, game.world( ) ) ||
			    !floor_there( off.m_demo, leaves + 1, game.world( ) ) )
				return false;

			// the tick it takes the jump up at, by where it was released.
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

			return true;
		}

		// a moving part it lands on must have come, though nothing is in the way.
		bool takeoff_needs_part( ) {
			run_t part;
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
			game_t still;
			still.m_gate                           = false;
			const body_reason_t on_it              = takeoff( part, still );
			part.m_partner.m_grounds[ 2 ].m_entity = 0;
			part.build( );

			return on_it == body_reason_t::door && takeoff( part, still ) == body_reason_t::none;
		}

		bool test_takeoff_door( ) {
			// each state of the door's animation.
			if( !takeoff_by_door_state( ) )
				return false;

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

			return takeoff_needs_part( );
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

			// with all there every step is taken.
			const std::int32_t last = run.m_demo.m_moments.back( ).m_tick;
			game_t             game;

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

			return is( next( 5, game ), body_choice_t::stand, body_reason_t::runner ) &&
			       is( next( 25, game ), body_choice_t::release, body_reason_t::runner ) &&
			       is( next( last, game ), body_choice_t::go, body_reason_t::none );
		}

		// ---- the world record demos ------------------------------------------------------

		// a board demo and its run's other one, as Replay::load reads them, with
		// the body built.
		bool load_pair( const std::string& bytes, const std::string& other, const std::string& game, run_t& run ) {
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
		bool recorded_carrier_serves( void* context, const demos::carrier_use_t& use ) {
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

			bool     ok = true;
			totals_t totals;

			// every board demo with its other one.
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
					++totals.m_runs;

					ok &= steps_are_free( demo, name );
					ok &= jumps_are_free( demo, name, totals );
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
