#include "files.h"
#include "takeover/run_timeline.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "user_data.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

// the points of a run a player can take over from: which there are, what they are called, and how many a real demo has.
namespace p2sr::tests {
	namespace {
		using demos::demo_moment_t;
		using demos::gate_kind_t;
		using demos::gate_t;
		using recorded_partner::replay_demo_t;
		using takeover::find_points;
		using takeover::point_kind_t;
		using takeover::run_point_t;
		using takeover::takeover_tick;

		// -- a made-up run --

		// it starts on the server's tick 600 and takes ten seconds.
		constexpr std::int32_t run_start{ 600 };
		constexpr std::int32_t run_ticks{ 600 };

		// the player walks along x the whole time, a unit a tick, and nothing else happens.
		replay_demo_t walking_run( std::int32_t ticks = run_ticks ) {
			replay_demo_t demo{ };
			demo.m_run_start = run_start;

			for( std::int32_t tick = 0; tick <= ticks; tick += 2 ) {
				demo_moment_t moment{ };
				moment.m_tick     = run_start + tick;
				moment.m_position = { static_cast< float >( tick ), 0.0f, 0.0f };
				moment.m_velocity = { ticks_per_second, 0.0f, 0.0f };
				demo.m_moments.push_back( moment );
			}

			demos::demo_usercmd_t last{ };
			last.m_tick = run_start + ticks;
			demo.m_commands.push_back( last );

			return demo;
		}

		// something opens so many ticks into the run.
		gate_t& add_gate( replay_demo_t& demo, std::int32_t ticks, gate_kind_t kind, const char* name = "" ) {
			gate_t gate{ };
			gate.m_kind  = kind;
			gate.m_open  = run_start + ticks;
			gate.m_close = -1;
			copy_text( gate.m_name, name );
			demo.m_gates.push_back( gate );

			return demo.m_gates.back( );
		}

		void add_portal( replay_demo_t& demo, std::int32_t ticks, std::int32_t portal, std::int32_t owner = 1 ) {
			gate_t& gate  = add_gate( demo, ticks, gate_kind_t::portal );
			gate.m_portal = portal;
			gate.m_owner  = owner;
		}

		// -- what is expected --

		struct expected_t {
			std::int32_t m_ticks;
			point_kind_t m_kind;
			const char*  m_name;
		};

		bool matches( const run_point_t& point, const expected_t& expected ) {
			if( point.m_ticks != expected.m_ticks || point.m_tick != run_start + expected.m_ticks )
				return false;

			return point.m_kind == expected.m_kind && std::strcmp( point.m_name, expected.m_name ) == 0;
		}

		bool all_match( const std::vector< run_point_t >& points, const std::vector< expected_t >& expected ) {
			const bool same = std::equal( points.begin( ), points.end( ), expected.begin( ), expected.end( ), matches );

			// say what came instead.
			for( const run_point_t& point : points ) {
				if( !same )
					std::printf( "    at %d: %s\n", point.m_ticks, point.m_name );
			}

			return same;
		}

		// -- the tests --

		// each kind by its name, numbered where the run has several, in the order they happen.
		bool test_names( ) {
			replay_demo_t demo = walking_run( );
			add_portal( demo, 300, 1 );
			add_portal( demo, 50, 1 );
			add_portal( demo, 100, 2 );

			add_gate( demo, 150, gate_kind_t::door, "door_0" );
			add_gate( demo, 200, gate_kind_t::fizzler, "fizzler_1" );
			add_gate( demo, 250, gate_kind_t::door, "Entrance_Door" );
			add_gate( demo, 400, gate_kind_t::door, "@exit_door" );

			// a moving part is no point, nor is a door that shuts.
			add_gate( demo, 450, gate_kind_t::mover, "lift" );

			gate_t& shut       = add_gate( demo, 500, gate_kind_t::door, "door_1" );
			shut.m_prop        = demos::gate_prop_t::playback_rate;
			shut.m_values[ 0 ] = -1;

			// one split was never reached.
			const split_t splits[]{ { "Ramp", 350 }, { "Button", no_time } };

			return all_match( find_points( demo, run_ticks, splits, 2 ),
			                  { { 50, point_kind_t::portal, "Blue portal 1" },
			                    { 100, point_kind_t::portal, "Orange portal" },
			                    { 150, point_kind_t::door, "Door opens" },
			                    { 200, point_kind_t::fizzler, "Fizzler off" },
			                    { 250, point_kind_t::door, "Entry door opens" },
			                    { 300, point_kind_t::portal, "Blue portal 2" },
			                    { 350, point_kind_t::split, "Ramp" },
			                    { 400, point_kind_t::door, "Exit door opens" } } );
		}

		// in coop only the robot's own portals count, by their own colours.
		bool test_coop_portals( ) {
			replay_demo_t demo = walking_run( );
			add_portal( demo, 100, 1, 1 );
			add_portal( demo, 200, 1, 2 );
			add_portal( demo, 300, 2, 2 );
			add_portal( demo, 400, 2, 1 );

			demo.m_robot    = robot_t::blue;
			const bool blue = all_match(
			    find_points( demo, run_ticks, nullptr, 0 ),
			    { { 100, point_kind_t::portal, "Blue portal" }, { 400, point_kind_t::portal, "Purple portal" } } );

			demo.m_robot      = robot_t::orange;
			const bool orange = all_match(
			    find_points( demo, run_ticks, nullptr, 0 ),
			    { { 200, point_kind_t::portal, "Orange portal" }, { 300, point_kind_t::portal, "Red portal" } } );

			return blue && orange;
		}

		// what falls within a third of a second is one point: the split, else the door, else the portal.
		bool test_merges( ) {
			replay_demo_t demo = walking_run( );
			add_portal( demo, 100, 1 );
			add_gate( demo, 110, gate_kind_t::door, "door_0" );
			add_portal( demo, 131, 2 );

			add_portal( demo, 300, 1 );
			add_gate( demo, 310, gate_kind_t::door, "door_1" );

			const split_t split{ "Button", 320 };

			return all_match( find_points( demo, run_ticks, &split, 1 ),
			                  { { 110, point_kind_t::door, "Door opens" },
			                    { 131, point_kind_t::portal, "Orange portal" },
			                    { 320, point_kind_t::split, "Button" } } );
		}

		// nothing from before the run or its start, and nothing in its last half second.
		bool test_start_and_end( ) {
			replay_demo_t demo = walking_run( );
			add_portal( demo, -40, 1 );
			add_portal( demo, 0, 1 );
			add_portal( demo, 1, 1 );
			add_portal( demo, 570, 2 );
			add_portal( demo, 595, 2 );

			return all_match(
			    find_points( demo, run_ticks, nullptr, 0 ),
			    { { 1, point_kind_t::portal, "Blue portal" }, { 570, point_kind_t::portal, "Orange portal" } } );
		}

		// a trip is the moment before it, a stop where the player came to stand for half a second.
		bool test_trips_and_stops( ) {
			replay_demo_t demo = walking_run( );

			for( demo_moment_t& moment : demo.m_moments ) {
				const std::int32_t ticks = moment.m_tick - run_start;

				// they stand from 200 to 230, and only to 328 from 300.
				if( ticks > 200 && ticks <= 230 )
					moment.m_position.m_x = 200.0f;

				if( ticks > 300 && ticks <= 328 )
					moment.m_position.m_x = 300.0f;

				// the step to 400 comes out of a portal far away.
				if( ticks >= 400 )
					moment.m_position.m_y = 1000.0f;

				// and a slow one is marked as a trip.
				moment.m_portal = ticks == 500;
			}

			return all_match( find_points( demo, run_ticks, nullptr, 0 ),
			                  { { 200, point_kind_t::stop, "Stop" },
			                    { 398, point_kind_t::trip, "Portal trip 1" },
			                    { 498, point_kind_t::trip, "Portal trip 2" } } );
		}

		// what the player picks up, each time.
		bool test_pickups( ) {
			replay_demo_t demo = walking_run( );

			for( const std::int32_t ticks : { 100, 300 } ) {
				recorded_partner::partner_held_t held{ };
				held.m_from = run_start + ticks;
				held.m_to   = run_start + ticks + 50;
				demo.m_held.push_back( held );
			}

			return all_match(
			    find_points( demo, run_ticks, nullptr, 0 ),
			    { { 100, point_kind_t::pickup, "Pickup 1" }, { 300, point_kind_t::pickup, "Pickup 2" } } );
		}

		// a player takes over on the point's tick, or before a trip that has barely ended there.
		bool test_takeover_tick( ) {
			replay_demo_t demo = walking_run( );

			for( demo_moment_t& moment : demo.m_moments )
				moment.m_portal = moment.m_tick == run_start + 200;

			const std::int32_t before_trip = run_start + 198;

			return takeover_tick( demo, run_start + 150 ) == run_start + 150 &&
			       takeover_tick( demo, run_start + 204 ) == before_trip &&
			       takeover_tick( demo, run_start + 240 ) == run_start + 240;
		}

		// the arrival elevator rides up and stands, and the runner shifts about in it: all of that is the start. the
		// first stop after they left it is a point.
		bool test_stop_in_elevator( ) {
			replay_demo_t demo = walking_run( );

			for( demo_moment_t& moment : demo.m_moments ) {
				const std::int32_t ticks = moment.m_tick - run_start;
				vector_t&          at    = moment.m_position;

				// up to 100, a step aside at 150, and out of it from 200 on.
				if( ticks <= 200 )
					at = { ticks < 150 ? 0.0f : 20.0f, 0.0f, static_cast< float >( std::min( ticks, 100 ) ) * 4.0f };
				else
					at = { static_cast< float >( std::min( ticks, 400 ) - 180 ), 0.0f, 400.0f };
			}

			return all_match( find_points( demo, run_ticks, nullptr, 0 ), { { 400, point_kind_t::stop, "Stop" } } );
		}

		// a trip between two portals so near each other that the step alone doesn't tell.
		bool test_near_portals( ) {
			replay_demo_t demo = walking_run( );
			add_portal( demo, 100, 1 );
			add_portal( demo, 150, 2 );
			demo.m_gates[ 0 ].m_position = { 300.0f, 0.0f, 36.0f };
			demo.m_gates[ 1 ].m_position = { 300.0f, 100.0f, 36.0f };

			// into the blue one at 300, out of the orange one.
			for( demo_moment_t& moment : demo.m_moments ) {
				if( moment.m_tick > run_start + 300 )
					moment.m_position.m_y = 100.0f;
			}

			return all_match( find_points( demo, run_ticks, nullptr, 0 ),
			                  { { 100, point_kind_t::portal, "Blue portal" },
			                    { 150, point_kind_t::portal, "Orange portal" },
			                    { 300, point_kind_t::trip, "Portal trip" } } );
		}

		// a run with too much in it still has points from its start to its end, and its split.
		bool test_most_points( ) {
			constexpr std::int32_t ticks{ 6000 };
			replay_demo_t          demo = walking_run( ticks );

			for( std::int32_t at = 30; at < ticks; at += 30 )
				add_portal( demo, at, 1 );

			const split_t                    split{ "Button", 3001 };
			const std::vector< run_point_t > points = find_points( demo, ticks, &split, 1 );

			if( points.size( ) > takeover::max_points || points.size( ) < takeover::max_points / 2 )
				return false;

			const bool whole = points.front( ).m_ticks < 300 && points.back( ).m_ticks > ticks - 300;

			return whole && std::any_of( points.begin( ), points.end( ), []( const run_point_t& point ) {
				       return point.m_kind == point_kind_t::split;
			       } );
		}

		// -- the whole run --

		// the speed at each tick, what happens around a moment, and the last one a player can take over at: half a
		// second before the run's end, or before the demo's when that was cut short.
		bool test_timeline( ) {
			replay_demo_t demo = walking_run( );
			add_portal( demo, 200, 1 );

			const takeover::run_timeline_t run     = takeover::read_timeline( demo, run_ticks, find_points( demo, run_ticks, nullptr, 0 ) );
			const bool                     lengths = run.m_ticks == run_ticks && run.m_latest == run_ticks - takeover::end_ticks &&
			                     run.m_speeds.size( ) == run_ticks + 1 && run.m_curve.size( ) == takeover::max_curve;

			// a unit a tick is 60 a second all the way.
			const bool even = std::all_of( run.m_speeds.begin( ), run.m_speeds.end( ),
			                               []( float speed ) { return speed > 59.0f && speed < 61.0f; } );

			const run_point_t* const portal = takeover::point_by( run, 200 );
			const bool               around = portal && portal->m_ticks == 200 && takeover::point_by( run, 599 ) == portal &&
			                    takeover::point_after( run, 199 ) == portal && !takeover::point_by( run, 199 ) &&
			                    !takeover::point_after( run, 200 );

			demo.m_commands.back( ).m_tick = run_start + 300;
			const bool cut_short           = takeover::read_timeline( demo, run_ticks, { } ).m_latest == 300 - takeover::end_ticks;

			if( !lengths || !even || !around || !cut_short )
				std::printf( "    run timeline: lengths %d even %d around %d cut short %d\n", lengths, even, around, cut_short );

			return lengths && even && around && cut_short;
		}

		// -- real demos --

		// the run's time. a guest's demo hardly has the timer, so there its length tells.
		std::int32_t time_of( const replay_demo_t& demo ) {
			if( demo.m_timer_seen >= 0 && demo.m_lag <= 0 )
				return demo.m_timer_seen - demo.m_run_start;

			return demo.m_moments.back( ).m_tick - recorded_partner::demo_tail - demo.m_run_start;
		}

		bool demo_has_points( const std::string& path ) {
			std::string   bytes;
			replay_demo_t demo;

			if( !read_file( path, bytes, 64u << 20 ) )
				return false;

			const auto* data = reinterpret_cast< const std::uint8_t* >( bytes.data( ) );

			if( !recorded_partner::read_replay( data, bytes.size( ), 0, 0, demo ) ) {
				std::printf( "    %s can't be read\n", path.c_str( ) );
				return false;
			}

			const std::vector< run_point_t > points = find_points( demo, time_of( demo ), nullptr, 0 );
			const bool                       good   = !points.empty( ) && points.size( ) <= takeover::max_points;

			if( !good )
				std::printf( "    %s has %zu points\n", path.c_str( ), points.size( ) );

			return good;
		}

		// every board demo (P2SR_TEST_DEMOS, as board_<id>.dem) gives 1 to 32 points.
		bool test_board_demos( ) {
			namespace fs = std::filesystem;

			const std::string folder = os::environment_variable( "P2SR_TEST_DEMOS" );
			std::size_t       read{ };
			std::size_t       good{ };

			for( const std::string& name : names_in( fs::u8path( folder ) ) ) {
				if( name.rfind( "board_", 0 ) != 0 )
					continue;

				++read;

				if( demo_has_points( folder + "/" + name ) )
					++good;
			}

			if( read == 0 )
				std::printf( "    run points of board demos: skipped (P2SR_TEST_DEMOS has no board demos)\n" );
			else
				std::printf( "    run points of board demos: %zu of %zu have 1 to 32\n", good, read );

			return good == read;
		}

		// a demo cut short has no point after its last input: the run doesn't get there.
		bool test_cut_short( ) {
			replay_demo_t demo = walking_run( );
			add_portal( demo, 200, 1 );
			add_portal( demo, 400, 2 );
			demo.m_commands.back( ).m_tick = run_start + 300;

			return all_match( find_points( demo, run_ticks, nullptr, 0 ),
			                  { { 200, point_kind_t::portal, "Blue portal" } } );
		}

		constexpr test_t tests[]{
		    { "run points names", test_names },
		    { "run points coop portals", test_coop_portals },
		    { "run points merges", test_merges },
		    { "run points start and end", test_start_and_end },
		    { "run points trips and stops", test_trips_and_stops },
		    { "run points pickups", test_pickups },
		    { "run points takeover tick", test_takeover_tick },
		    { "run points stop in the elevator", test_stop_in_elevator },
		    { "run points near portals", test_near_portals },
		    { "run points most", test_most_points },
		    { "run points cut short", test_cut_short },
		    { "run points timeline", test_timeline },
		    { "run points board demos", test_board_demos },
		};
	}

	const add_tests_t add{ tests };
}
