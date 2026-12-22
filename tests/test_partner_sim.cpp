#include "partner_sim.h"
#include "recorded_partner/partner_body.h"
#include "recorded_partner/partner_relations.h"
#include "test_partner_run.h"
#include "tests.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// the partner played without the game (#1564, partner_sim.h): made-up pairs
// that show each fault it finds, then every record pair, late in hundreds of
// ways.
namespace p2sr::tests {
	namespace {
		using namespace recorded_partner;

		// ---- made-up pairs -----------------------------------------------------------------------

		constexpr int blue{ 0 };
		constexpr int orange{ 1 };

		// two robots that play a run of 200 ticks, orange 600 units beside blue.
		// what a test changes in it is what makes the fault.
		struct made_up_t {
			demos::robot_track_t         m_tracks[ 2 ];
			std::vector< demos::gate_t > m_gates;
			demos::map_io_t              m_io;
			sim_pair_t                   m_pair;

			made_up_t( ) {
				for( int robot = 0; robot < 2; ++robot ) {
					m_tracks[ robot ].m_robot = robot == blue ? robot_t::blue : robot_t::orange;
					m_tracks[ robot ].m_grounds.push_back( { 0, 0 } );
				}
			}
			void flies( int robot, std::int32_t from, std::int32_t landing ) {
				m_tracks[ robot ].m_grounds.push_back( { from, -1 } );
				m_tracks[ robot ].m_grounds.push_back( { landing, 0 } );
			}
			// 200 units, through a portal on the step after a tick, and on.
			void walks_through( int robot, std::int32_t tick, float y ) {
				demos::robot_track_t& track = m_tracks[ robot ];
				moves( track, 0, { 780.0f, y, 0.0f } );
				moves( track, tick, { 980.0f, y, 0.0f } );
				moves( track, tick + 1, { 2020.0f, y, 0.0f } );
				moves( track, 200, { 2400.0f, y, 0.0f } );
			}
			void stands( int robot, float y ) {
				moves( m_tracks[ robot ], 200, { 0.0f, y, 0.0f } );
			}
			// a robot's portals at 1000 and 2000: the second from one tick to another.
			void portals( int robot, std::int32_t open, std::int32_t close, float y ) {
				m_gates.push_back( gate( "portal 1", demos::gate_kind_t::portal, 10, -1, { 1000.0f, y, 0.0f }, robot + 1 ) );
				m_gates.push_back( gate( "portal 2", demos::gate_kind_t::portal, open, close, { 2000.0f, y, 0.0f }, robot + 1 ) );
				m_gates[ m_gates.size( ) - 2 ].m_portal = 1;
				m_gates.back( ).m_portal                = 2;
			}
			replay_demo_t& demo( int robot ) noexcept {
				return m_pair.m_robots[ robot ].m_demo;
			}
			void build( ) {
				for( int robot = 0; robot < 2; ++robot ) {
					replay_demo_t& own = demo( robot );
					own.m_robot        = m_tracks[ robot ].m_robot;
					own.m_run_start    = 0;
					own.m_last_server  = 200;
					own.m_gates        = m_gates;
					for( const demos::track_moment_t& one : m_tracks[ robot ].m_moments )
						own.m_moments.push_back( { one.m_tick, one.m_position, { }, { }, 0u, 0u, one.m_tick } );
					build_body( own, m_tracks[ robot ], &m_tracks[ 1 - robot ] );
					build_relations( own, &m_io, m_tracks[ 1 - robot ], m_tracks[ robot ], &m_pair.m_robots[ robot ].m_untied );
					m_pair.m_robots[ robot ].m_track = m_tracks[ robot ];
				}
			}
			// orange's one tie, which stands somewhere else than the scan has it.
			void keep_at( std::int32_t block ) {
				tie_t& tie  = demo( orange ).m_ties.front( );
				tie.m_kind  = tie_kind_t::keep;
				tie.m_block = block;
			}
			// orange as the partner, blue as the runner.
			std::vector< sim_fault_t > play( const std::vector< sim_delay_t >& delays = { } ) {
				prepare( m_pair, &m_io );
				return simulate( m_pair, orange, delays );
			}
		};

		// the last fault of a run is this one.
		bool ends_with( const char* name, const std::vector< sim_fault_t >& faults, sim_fault_kind_t kind, const char* what, bool judged = true ) {
			if( !faults.empty( ) && faults.back( ).m_kind == kind && faults.back( ).m_what == what && faults.back( ).m_judged == judged )
				return true;
			std::printf( "    %s: %zu faults\n", name, faults.size( ) );
			for( const sim_fault_t& fault : faults )
				std::printf( "      %s: %s, partner at %d, runner at %d, ticks %d%s\n", sim_fault_name( fault.m_kind ), fault.m_what.c_str( ), fault.m_partner, fault.m_runner, fault.m_ticks,
				             fault.m_judged ? "" : ", not judged" );
			return false;
		}

		// blue goes through orange's portals at 49; orange shoots one away at 100.
		void use_then_end( made_up_t& run ) {
			run.walks_through( blue, 49, 0.0f );
			run.stands( orange, 600.0f );
			run.portals( orange, 30, 106, 0.0f );
			run.build( );
		}

		// blue 150 ticks late: with its tie orange waits, without it the portals are gone.
		bool test_missing_tie( ) {
			made_up_t tied, untied;
			use_then_end( tied );
			use_then_end( untied );
			untied.demo( orange ).m_ties.clear( );
			bool ok = tied.play( { { 40, 150 } } ).empty( ) && simulate( tied.m_pair, orange, { } ).empty( ) && simulate( tied.m_pair, orange, { }, true ).empty( ) &&
			          simulate( tied.m_pair, blue, { } ).empty( );
			ok &= ends_with( "missing tie", untied.play( { { 40, 150 } } ), sim_fault_kind_t::ended, "portals without a tie" );
			return ok && simulate( untied.m_pair, orange, { } ).empty( );
		}

		// nobody is late, but orange stands from 35 until blue is through at 49.
		bool test_stood( ) {
			made_up_t run;
			use_then_end( run );
			run.keep_at( 35 );
			const std::vector< sim_fault_t > faults = run.play( );
			return ends_with( "stood", faults, sim_fault_kind_t::stood, "keep" ) && faults.size( ) == 1 && faults.back( ).m_ticks >= 13 && faults.back( ).m_ticks <= 16;
		}

		// blue needs what orange does at 60 at 49; then at 190, when orange stands
		// at 99 until blue is through: neither goes on.
		bool test_waits( ) {
			made_up_t late, never;
			use_then_end( late );
			use_then_end( never );
			prepare( late.m_pair, nullptr );
			prepare( never.m_pair, nullptr );
			for( sim_need_t& need : late.m_pair.m_robots[ blue ].m_needs )
				need.m_from = 60;
			for( sim_need_t& need : never.m_pair.m_robots[ blue ].m_needs )
				need.m_from = need.m_until = 190;
			return ends_with( "waited", simulate( late.m_pair, orange, { } ), sim_fault_kind_t::waited, "portals", false ) &&
			       ends_with( "deadlock", simulate( never.m_pair, orange, { } ), sim_fault_kind_t::deadlock, "it: keep, the runner: portals" );
		}

		// blue jumps after 30 to portals orange makes at 50, but orange stands at 40.
		bool test_late( ) {
			made_up_t run;
			run.walks_through( blue, 69, 0.0f );
			run.flies( blue, 31, 90 );
			run.stands( orange, 600.0f );
			run.portals( orange, 50, -1, 0.0f );
			run.build( );
			run.keep_at( 40 );
			return ends_with( "late", run.play( ), sim_fault_kind_t::late, "portals" );
		}

		// orange jumps at 40 to portals blue makes at 50, and blue stops at 35,
		// near enough to be trusted: it falls. at 45 it couldn't know.
		bool test_broke( ) {
			made_up_t run;
			run.walks_through( orange, 60, 600.0f );
			run.flies( orange, 41, 80 );
			run.stands( blue, 0.0f );
			run.portals( blue, 50, -1, 600.0f );
			run.build( );
			return ends_with( "broke", run.play( { { 35, 200 } } ), sim_fault_kind_t::broke, "portals" ) &&
			       simulate( run.m_pair, orange, { { 45, 200 } } ).empty( ) && simulate( run.m_pair, orange, { } ).empty( ) &&
			       ends_with( "stopped twice", simulate( run.m_pair, orange, { { 35, 200 }, { 45, 200 } } ), sim_fault_kind_t::broke, "portals" );
		}

		// orange goes through a door blue opens at 80, beside a portal, where the
		// rules look at no door; blue stops at 50. whose act opened it only the map says.
		bool test_ghosted( ) {
			bool ok = true;
			for( const bool known : { true, false } ) {
				made_up_t run;
				moves( run.m_tracks[ orange ], 0, { 800.0f, 600.0f, 0.0f } );
				moves( run.m_tracks[ orange ], 200, { 1200.0f, 600.0f, 0.0f } );
				run.stands( blue, 0.0f );
				run.portals( blue, 30, -1, 640.0f );
				run.m_gates.push_back( gate( "door", demos::gate_kind_t::door, 80, -1, { 1001.0f, 600.0f, 0.0f } ) );
				demos::gate_change_t change{ };
				change.m_tick  = 80;
				change.m_kind  = demos::gate_kind_t::door;
				change.m_value = 1;
				copy_text( change.m_name, sizeof( change.m_name ), "door" );
				run.demo( orange ).m_gate_changes.push_back( change );
				if( known ) {
					add_entity( run.m_io, "prop_button", "button", { }, { { "OnPressed", "door", "SetAnimation" } } );
					add_entity( run.m_io, "prop_dynamic", "door", { 1001.0f, 600.0f, 0.0f } );
					run.demo( blue ).m_outcomes.push_back( outcome( 78, outcome_kind_t::use, "button" ) );
				}
				run.build( );
				ok &= ends_with( "ghosted", run.play( { { 50, 300 } } ), sim_fault_kind_t::ghosted, "door", known ) && simulate( run.m_pair, orange, { } ).empty( );
			}
			return ok;
		}

		// orange goes through blue's portals at 60, which blue shoots away at 100;
		// it stands at 50 until blue is through its own at 120.
		bool test_left( ) {
			made_up_t run;
			run.walks_through( blue, 120, 0.0f );
			run.walks_through( orange, 60, 600.0f );
			run.portals( orange, 30, 150, 0.0f );
			run.portals( blue, 30, 100, 600.0f );
			run.build( );
			run.keep_at( 50 );
			return ends_with( "left", run.play( ), sim_fault_kind_t::left, "portals" );
		}

		// ---- the record pairs -----------------------------------------------------------------

		constexpr int          late_runs{ 200 };
		constexpr unsigned int max_delays{ 5 };
		// how late, in ticks: most runs as a player is who misses a jump's rhythm,
		// the rest as one who stops to look.
		constexpr unsigned int short_runs{ 150 };
		constexpr std::int32_t shortest{ 10 };
		constexpr std::int32_t longest_short{ 60 };
		constexpr std::int32_t longest{ 600 };

		// the seed's delays: up to max_delays stands at ticks the runner is on the ground.
		std::vector< sim_delay_t > late_by( const sim_robot_t& runner, unsigned int seed ) {
			std::vector< std::int32_t > ground;
			for( std::size_t tick = static_cast< std::size_t >( runner.m_demo.m_run_start ); tick < runner.m_demo.m_on_ground.size( ); ++tick ) {
				if( runner.m_demo.m_on_ground[ tick ] )
					ground.push_back( static_cast< std::int32_t >( tick ) );
			}
			std::mt19937               random{ seed };
			std::vector< sim_delay_t > delays;
			const std::int32_t         most = seed < short_runs ? longest_short : longest;
			for( unsigned int left = 1 + random( ) % max_delays; left > 0 && !ground.empty( ); --left ) {
				const std::int32_t tick = ground[ random( ) % ground.size( ) ];
				delays.push_back( { tick, shortest + static_cast< std::int32_t >( random( ) % static_cast< unsigned int >( most - shortest + 1 ) ) } );
			}
			std::sort( delays.begin( ), delays.end( ), []( const sim_delay_t& left, const sim_delay_t& right ) {
				return left.m_tick < right.m_tick;
			} );
			return delays;
		}

		// one side of a pair: how many of its runs passed, failed only for what the
		// simulated world doesn't know, and had each fault.
		struct side_result_t {
			int         m_passed{ };
			int         m_unjudged{ };
			int         m_faults[ sim_fault_kinds ]{ };
			std::size_t m_unknown{ };  // the needs on its path that aren't in the simulated world
			std::string m_text;        // each cause once, the most runs a little late first
		};

		void play_side( const board_pair_t& names, const sim_pair_t& pair, int partner, side_result_t& result ) {
			// a cause: its fault, what it was about and where the partner was.
			struct cause_t {
				int         m_runs{ };
				int         m_short{ };  // of them on time, or late by longest_short at most
				int         m_last{ -3 };
				std::string m_first;
			};
			std::map< std::string, cause_t > causes;
			result.m_unknown = pair.m_robots[ partner ].m_unjudged;
			for( int run = -2; run < late_runs; ++run ) {
				const bool                       absent = run == -1;
				const std::vector< sim_delay_t > delays = run < 0 ? std::vector< sim_delay_t >{ } : late_by( pair.m_robots[ 1 - partner ], static_cast< unsigned int >( run ) );
				bool                             has[ sim_fault_kinds ]{ };
				bool                             judged{ }, failed{ };
				for( const sim_fault_t& fault : simulate( pair, partner, delays, absent ) ) {
					cause_t& cause = causes[ ( fault.m_judged ? "" : "not judged: " ) + std::string( sim_fault_name( fault.m_kind ) ) + ": " + fault.m_what + ", partner at " + std::to_string( fault.m_partner ) ];
					// the last time they were late before it.
					const auto after = std::find_if( delays.begin( ), delays.end( ), [ & ]( const sim_delay_t& one ) {
						return one.m_tick > fault.m_runner;
					} );
					if( cause.m_runs == 0 )
						cause.m_first = ", runner at " + std::to_string( fault.m_runner ) + ( fault.m_ticks > 0 ? ", ticks " + std::to_string( fault.m_ticks ) : "" ) +
						                ( run == -2 ? " (on time)" : absent ? " (runner absent)"
						                                                    : " (seed " + std::to_string( run ) + ( after == delays.begin( ) ? "" : ", late by " + std::to_string( std::prev( after )->m_ticks ) + " at " + std::to_string( std::prev( after )->m_tick ) ) + ")" );
					cause.m_short += cause.m_last != run && ( run == -2 || ( run >= 0 && run < static_cast< int >( short_runs ) ) );
					cause.m_runs += cause.m_last != run;
					cause.m_last = run;
					// a late runner may be in the way of its jump, as two players are.
					const bool fails = fault.m_kind != sim_fault_kind_t::bumped || run == -2;
					failed |= fails;
					judged |= fails && fault.m_judged;
					has[ static_cast< std::size_t >( fault.m_kind ) ] |= fault.m_judged;
				}
				result.m_passed += !failed;
				result.m_unjudged += failed && !judged;
				for( std::size_t kind = 0; kind < sim_fault_kinds; ++kind )
					result.m_faults[ kind ] += has[ kind ];
			}
			std::vector< std::pair< std::string, cause_t > > sorted( causes.begin( ), causes.end( ) );
			std::stable_sort( sorted.begin( ), sorted.end( ), []( const auto& left, const auto& right ) {
				return std::make_pair( left.second.m_short, left.second.m_runs ) > std::make_pair( right.second.m_short, right.second.m_runs );
			} );
			for( const auto& cause : sorted )
				result.m_text += "      " + std::string( names.m_name ) + ", partner " + ( partner == blue ? "blue" : "orange" ) + ", " + std::to_string( cause.second.m_runs ) + " runs (" + std::to_string( cause.second.m_short ) + " short): " + cause.first + cause.second.m_first + "\n";
		}

		// what a chamber's runs are played with, to read its faults by.
		void describe( const sim_pair_t& pair ) {
			for( int own = 0; own < 2; ++own ) {
				const sim_robot_t& robot = pair.m_robots[ own ];
				std::printf( "    %s, from %d:\n", own == 0 ? "blue" : "orange", robot.m_demo.m_run_start );
				for( const sim_need_t& need : robot.m_needs )
					std::printf( "      needs %d to %d: %s, there from %d until %d of the other's%s%s\n", need.m_first, need.m_last, need.m_what, need.m_from, need.m_until,
					             need.m_item == no_item ? ", a touch" : "", need.m_judged ? "" : ", not judged" );
				for( const tie_t& tie : robot.m_demo.m_ties )
					std::printf( "      %s %s: at %d for %d to %d, ended %d, run's runner off at %d, uses %d\n", tie_kind_name( tie.m_kind ), thing_kind_name( tie.m_touch.m_kind ), tie.m_block,
					             tie.m_touch.m_first, tie.m_touch.m_last, tie.m_touch.m_end, tie.m_takeoff, tie.m_uses );
				for( const flight_t& flight : robot.m_demo.m_flights ) {
					if( flight.m_takeoff > robot.m_demo.m_run_start )
						std::printf( "      flies %d to %d\n", flight.m_takeoff, flight.m_landing );
				}
			}
		}

		bool load_side( const char* own, const char* other, sim_robot_t& robot, demos::map_io_t& io ) {
			demos::robot_track_t runner;
			const bool           read = board_links( own, other, robot.m_demo, runner, robot.m_track, io );
			build_relations( robot.m_demo, &io, runner, robot.m_track, &robot.m_untied );
			return read;
		}

		// the pair's partner with a player's own demo of the chamber as the runner:
		// every stand of it, and what ended the run.
		void play_player( const char* name, const sim_pair_t& pair, const std::string& path ) {
			std::string   bytes;
			sim_robot_t   player;
			const bool    read  = read_file( path, bytes, 64u << 20 );
			const robot_t robot = demos::recorded_robot( bytes_of( bytes ), bytes.size( ) );
			if( !read || !read_replay( bytes_of( bytes ), bytes.size( ), robot == robot_t::orange ? 1 : 0, 0, player.m_demo ) ||
			    !demos::read_robot_track( bytes_of( bytes ), bytes.size( ), robot, player.m_track ) ) {
				std::printf( "    %s: %s can't be read\n", name, path.c_str( ) );
				return;
			}
			on_ground_ticks( player.m_demo.m_moments, player.m_track, player.m_demo.m_on_ground );
			const int partner = robot == robot_t::orange ? blue : orange;
			std::printf( "    %s, partner %s, the runner from %d of %s:\n", name, partner == blue ? "blue" : "orange", player.m_demo.m_run_start, path.c_str( ) );
			for( const sim_fault_t& fault : simulate( pair, partner, { }, false, &player ) )
				std::printf( "      %s%s: %s, partner at %d, %d ticks into the run, ticks %d\n", fault.m_judged ? "" : "not judged: ", sim_fault_name( fault.m_kind ), fault.m_what.c_str( ), fault.m_partner,
				             fault.m_runner - player.m_demo.m_run_start, fault.m_ticks );
		}

		// every record pair, both sides: the partner with a runner on time, one
		// who never moves, and late_runs late ones. P2SR_TEST_PAIR (a chamber's
		// name) plays that one only, P2SR_TEST_RUNNER (a demo of it) with that
		// demo's player only.
		bool test_record_pairs( ) {
			if( os::environment_variable( "P2SR_TEST_DEMOS" ).empty( ) || os::environment_variable( "P2SR_TEST_GAME" ).empty( ) ) {
				std::printf( "    partner sim record pairs: skipped (no P2SR_TEST_DEMOS demos or P2SR_TEST_GAME)\n" );
				return true;
			}
			constexpr std::size_t        count  = std::size( board_pairs );
			const std::string            only   = os::environment_variable( "P2SR_TEST_PAIR" );
			const std::string            player = os::environment_variable( "P2SR_TEST_RUNNER" );
			std::vector< side_result_t > results( count * 2 );
			std::vector< std::uint8_t >  read( count );
			std::atomic_size_t           next{ };
			const auto                   work = [ & ] {
                for( std::size_t at = next++; at < count; at = next++ ) {
                    const board_pair_t& names = board_pairs[ at ];
                    if( !only.empty( ) && only != names.m_name )
                        continue;
                    sim_pair_t      pair;
                    demos::map_io_t io;
                    read[ at ] = load_side( names.m_blue, names.m_orange, pair.m_robots[ 0 ], io ) && load_side( names.m_orange, names.m_blue, pair.m_robots[ 1 ], io );
                    if( !read[ at ] ) {
                        std::printf( "    %s: a demo or the map is missing\n", names.m_name );
                        continue;
                    }
                    prepare( pair, &io );
                    if( !only.empty( ) && !player.empty( ) ) {
                        play_player( names.m_name, pair, player );
                        continue;
                    }
                    if( !only.empty( ) )
                        describe( pair );
                    for( int partner = 0; partner < 2; ++partner )
                        play_side( names, pair, partner, results[ at * 2 + static_cast< std::size_t >( partner ) ] );
                }
			};
			std::vector< std::thread > workers;
			for( unsigned int index = 0; index < std::max( std::thread::hardware_concurrency( ), 1u ); ++index )
				workers.emplace_back( work );
			for( std::thread& worker : workers )
				worker.join( );

			for( const side_result_t& result : results )
				std::fputs( result.m_text.c_str( ), stdout );
			// runs; those with neither passed nor not judged failed.
			std::printf( "    | chamber | partner | passed | not judged" );
			for( std::size_t kind = 0; kind < sim_fault_kinds; ++kind )
				std::printf( " | %s", sim_fault_name( static_cast< sim_fault_kind_t >( kind ) ) );
			std::printf( " | needs not in the world |\n" );
			for( std::size_t at = 0; at < count * 2; ++at ) {
				if( !read[ at / 2 ] )
					continue;
				std::printf( "    | %s | %s | %d | %d", board_pairs[ at / 2 ].m_name, at % 2 == 0 ? "blue" : "orange", results[ at ].m_passed, results[ at ].m_unjudged );
				for( const int faults : results[ at ].m_faults )
					std::printf( " | %d", faults );
				std::printf( " | %zu |\n", results[ at ].m_unknown );
			}
			return true;
		}

		constexpr test_t tests[]{
		    { "partner sim missing tie", test_missing_tie },
		    { "partner sim stood", test_stood },
		    { "partner sim waits", test_waits },
		    { "partner sim late", test_late },
		    { "partner sim broke", test_broke },
		    { "partner sim ghosted", test_ghosted },
		    { "partner sim left", test_left },
		    { "partner sim record pairs", test_record_pairs },
		};
	}

	// the simulator's tests go here, in this file only.
	test_table_t partner_sim_tests( ) noexcept {
		return make_table( tests );
	}
}
