#include "boards/boards.h"
#include "boards_test_support.h"
#include "cm_maps.h"
#include "config.h"
#include "events.h"
#include "leaderboard.h"
#include "run/timer.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "ticks.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

// the run picked with Compare on each chamber's board, and how the next start finds it again.
namespace p2sr::tests {
	namespace {
		// a chamber's board arrives.
		void put_board( boards_rig_t& rig, const char* map, std::vector< leaderboard::board_entry_t > board,
		                leaderboard::source_t source = leaderboard::source_t::new_boards ) {
			rig.m_boards.set_board( map, std::move( board ), board_status_t::ok, source, g_board_now );
		}

		void put_two_boards( boards_rig_t& rig ) {
			put_board( rig, "sp_a1_intro3", changelog_board( 20 ) );
			put_board( rig, "sp_a1_intro4", changelog_board( 20 ) );
		}

		// the client started again: new boards, over the leaderboard's cache and this config.
		bool restart( boards_rig_t& rig, Config& config ) {
			// the worker, when the client's stop ended it.
			if( !rig.m_leaderboard.install( config, rig.m_store, rig.m_folder.path( ) ) )
				return false;

			boards::boards_sources_t sources{ };
			sources.m_leaderboard = &rig.m_leaderboard;
			sources.m_config      = &config;
			sources.m_clock       = &board_clock_plain;
			sources.m_user_data   = rig.m_folder.path( );

			if( !rig.m_boards.install( sources ) )
				return false;

			rig.m_boards.switch_to( true );
			return true;
		}

		bool restart( boards_rig_t& rig ) {
			return restart( rig, rig.m_config );
		}

		// who "Board run" compares against on a chamber, as the splits name them; "" for nobody.
		bool compares( boards_rig_t& rig, const char* map, const char* label ) {
			timer::board_run_t run{ };
			rig.m_boards.board_run( map, timer::comparison_t::board_run, run );

			return text_is( run.m_label, label );
		}

		// the picks as the config keeps them.
		bool keeps( const boards_rig_t& rig, const char* picks ) {
			const Config& config = rig.m_config;
			return text_is( config.text( config.find( boards::Boards::compared_setting ) ), picks );
		}

		// the picked run is compared again after a start: the timer's first attempt has its splits, and the ghost
		// gets its demo.
		bool test_picked_run_returns( ) {
			boards_rig_t rig;

			if( !rig.start( ) || !write_walk_set( rig.m_folder.path( ), "sp_a1_intro3" ) )
				return false;

			// the third run is picked, and the splits compare against it.
			timer::Timer& timer  = rig.m_timer;
			rig.m_network.m_demo = walking_demo( "sp_a1_intro3" );
			put_board( rig, "sp_a1_intro3", changelog_board( 20 ) );

			if( !rig.start_timer( "sp_a1_intro3" ) || !rig.m_boards.compare( "sp_a1_intro3", 2 ) )
				return false;

			timer.set_comparison( timer::comparison_t::board_run );
			rig.m_client.stop( );

			// the next start, and the chamber's board.
			if( !restart( rig ) )
				return false;

			put_board( rig, "sp_a1_intro3", changelog_board( 20 ) );

			if( !rig.start_timer( "sp_a1_intro3" ) )
				return false;

			// its splits are worked out from its demo again, for the first attempt.
			split_t      splits[ 8 ]{ };
			std::int32_t ticks{ };

			const bool ready = wait_until( rig.m_boards, [ & ] {
				return run_splits( rig.m_boards, "sp_a1_intro3", timer::comparison_t::board_run, ticks, splits, 8 ) == 2;
			} );
			rig.m_events.dispatch( cm_timer_start_event_t{ 0 } );
			const bool compared = ready && text_is( timer.compare_label( ), "runner 3 (#3)" ) &&
			                      timer.compare_split_count( ) == 2 &&
			                      timer.compare_ticks( ) == ticks_from_centiseconds( 2002, default_interval_per_tick );

			// and the ghost races that demo.
			char       demo[ 512 ]{ };
			const bool raced = wait_until( rig.m_boards, [ & ] {
				return rig.m_boards.run_demo( "sp_a1_intro3", timer::comparison_t::board_run, robot_t::none, demo,
				                              sizeof( demo ) ) == boards::run_status_t::ready;
			} );

			return compared && raced && std::strstr( demo, "board_502.dem" ) != nullptr;
		}

		// the recorded partner of Doors' picked run is played from this demo.
		bool partner_is( boards_rig_t& rig, robot_t robot, const char* file ) {
			char       path[ 512 ]{ };
			const bool ready = wait_until( rig.m_boards, [ & ] {
				return rig.m_boards.partner_demo( "mp_coop_doors", timer::comparison_t::board_run, robot, path,
				                                  sizeof( path ), nullptr ) == boards::run_status_t::ready;
			} );

			return ready && std::strstr( path, file ) != nullptr;
		}

		// after a start the recorded partner plays the picked coop run again, as either robot. either player's demo
		// finds the run: they change places once a demo says who was blue.
		bool test_picked_run_partner( ) {
			boards_rig_t rig;

			if( !rig.start( ) )
				return false;

			// the second run is picked on a board that doesn't say who was blue.
			put_board( rig, "mp_coop_doors", coop_board( 3, false ) );
			const bool picked = rig.m_boards.compare( "mp_coop_doors", 1 ) && restart( rig );

			// the next start's board does: the first player was orange.
			auto board = coop_board( 3, true );
			std::swap( board[ 1 ].m_runners[ 0 ], board[ 1 ].m_runners[ 1 ] );
			put_board( rig, "mp_coop_doors", board );

			return picked && partner_is( rig, robot_t::blue, "board_703.dem" ) &&
			       partner_is( rig, robot_t::orange, "board_702.dem" );
		}

		// the run on this place is picked on every chamber's board.
		bool pick_everywhere( boards_rig_t& rig, std::int32_t row ) {
			for( const cm_map_t& chamber : cm_maps ) {
				put_board( rig, chamber.m_file, changelog_board( 5 ) );
				if( !rig.m_boards.compare( chamber.m_file, row ) )
					return false;
			}

			return true;
		}

		// however often runs are picked, the text has one line a chamber.
		bool one_line_a_chamber( boards_rig_t& rig ) {
			if( !pick_everywhere( rig, 2 ) || !pick_everywhere( rig, 4 ) )
				return false;

			const std::string picks = rig.m_config.text( rig.m_config.find( boards::Boards::compared_setting ) );
			const auto        lines = std::count( picks.begin( ), picks.end( ), '\n' );

			return static_cast< std::size_t >( lines ) == cm_map_count;
		}

		// each chamber keeps its own run, and another one picked there replaces it.
		bool test_picked_run_per_chamber( ) {
			boards_rig_t rig;

			if( !rig.start( ) )
				return false;

			// a run on each of two chambers.
			put_two_boards( rig );
			const bool picked = rig.m_boards.compare( "sp_a1_intro3", 2 ) &&
			                    rig.m_boards.compare( "sp_a1_intro4", 4 ) && restart( rig );
			put_two_boards( rig );
			const bool own = picked && compares( rig, "sp_a1_intro3", "runner 3 (#3)" ) &&
			                 compares( rig, "sp_a1_intro4", "runner 5 (#5)" );

			// another one on the first.
			const bool again = rig.m_boards.compare( "sp_a1_intro3", 6 ) && restart( rig );
			put_two_boards( rig );
			const bool replaced = again && compares( rig, "sp_a1_intro3", "runner 7 (#7)" ) &&
			                      compares( rig, "sp_a1_intro4", "runner 5 (#5)" ) &&
			                      keeps( rig, "sp_a1_intro4 new 504 7004\nsp_a1_intro3 new 506 7006\n" );

			return own && replaced && one_line_a_chamber( rig );
		}

		// the board loses the picked third run and has it again: the WR stands in meanwhile, and the pick stays.
		bool run_leaves_and_returns( boards_rig_t& rig ) {
			auto board = changelog_board( 20 );
			board.erase( board.begin( ) + 2 );
			put_board( rig, "sp_a1_intro3", board );
			const bool record = compares( rig, "sp_a1_intro3", "runner 1 (WR)" ) &&
			                    rig.m_boards.record_stands_in( "sp_a1_intro3" ) &&
			                    keeps( rig, "sp_a1_intro3 new 502 7002\n" );

			// it is back, on another place.
			board = changelog_board( 20 );
			std::swap( board[ 1 ], board[ 2 ] );
			put_board( rig, "sp_a1_intro3", board );

			return record && compares( rig, "sp_a1_intro3", "runner 3 (#3)" ) &&
			       !rig.m_boards.record_stands_in( "sp_a1_intro3" );
		}

		// a picked run that isn't on the board gives the WR, in the session it was picked in and after a start.
		bool test_picked_run_off_the_board( ) {
			boards_rig_t rig;

			if( !rig.start( ) )
				return false;

			// with no run picked, the WR stands in too.
			put_board( rig, "sp_a1_intro3", changelog_board( 20 ) );
			const bool none = rig.m_boards.record_stands_in( "sp_a1_intro3" );

			const bool session = rig.m_boards.compare( "sp_a1_intro3", 2 ) && run_leaves_and_returns( rig );
			const bool started = restart( rig ) && run_leaves_and_returns( rig );

			// the board's first run, picked, is the player's run.
			const bool first = rig.m_boards.compare( "sp_a1_intro3", 0 ) &&
			                   compares( rig, "sp_a1_intro3", "runner 1 (#1)" ) &&
			                   !rig.m_boards.record_stands_in( "sp_a1_intro3" );

			return none && session && started && first;
		}

		// while the WR stands in, an old board is asked for again, so the picked run is back without a screen that asks.
		bool test_picked_run_is_asked_for( ) {
			boards_rig_t                              rig;
			std::vector< leaderboard::board_entry_t > board;
			const std::string                         body = fixture( "map_sp_47458.json" );

			if( !rig.start( ) || !leaderboard::parse_sp_board( body.data( ), body.size( ), board ) )
				return false;

			// the third run is picked, and the next start has a board without it.
			put_board( rig, "sp_a1_intro3", board );
			const bool picked = rig.m_boards.compare( "sp_a1_intro3", 2 ) && restart( rig );
			board.erase( board.begin( ) + 2 );
			put_board( rig, "sp_a1_intro3", board );

			// the network has it.
			g_board_now += Leaderboard::board_ttl;
			const bool record = compares( rig, "sp_a1_intro3", "i spider (WR)" );
			const bool back   = wait_until( rig.m_boards,
			                                [ & ] { return !rig.m_boards.record_stands_in( "sp_a1_intro3" ); } );

			return picked && record && back && compares( rig, "sp_a1_intro3", "madin (#3)" );
		}

		// the old boards, which answer when the new ones can't, know a run by the same changelog id and another demo
		// id, so a run picked on either is found on the other. a demo id counts on its own boards only.
		bool test_picked_run_on_both_boards( ) {
			boards_rig_t                              rig;
			std::vector< leaderboard::board_entry_t > board;
			std::vector< leaderboard::board_entry_t > old_board;
			const std::string                         body     = fixture( "map_sp_47458.json" );
			const std::string                         old_body = fixture( "old_chamber_47458.json" );

			if( !rig.start( ) || !leaderboard::parse_sp_board( body.data( ), body.size( ), board ) ||
			    !leaderboard::parse_old_chamber( old_body.data( ), old_body.size( ), old_board ) )
				return false;

			// the first run is picked on the new boards (their demo 166711), and the old ones answer the next start.
			put_board( rig, "sp_a1_intro3", board );
			const bool picked = rig.m_boards.compare( "sp_a1_intro3", 0 ) && restart( rig );
			put_board( rig, "sp_a1_intro3", old_board, leaderboard::source_t::old_boards );
			const bool same = picked && compares( rig, "sp_a1_intro3", "Zonji (#1)" );

			// without it there, an old run with that number isn't it.
			old_board.erase( old_board.begin( ) );
			old_board[ 3 ].m_runners[ 0 ].m_demo_id      = 166711;
			old_board[ 3 ].m_runners[ 0 ].m_changelog_id = 166711;
			put_board( rig, "sp_a1_intro3", old_board, leaderboard::source_t::old_boards );
			const bool other = compares( rig, "sp_a1_intro3", "MilkyFrenchToast (WR)" );

			// the next run is picked there, and the new boards answer again.
			const bool old_pick = rig.m_boards.compare( "sp_a1_intro3", 0 ) &&
			                      keeps( rig, "sp_a1_intro3 old 349617 349617\n" ) && restart( rig );
			put_board( rig, "sp_a1_intro3", board );

			return same && other && old_pick && compares( rig, "sp_a1_intro3", "MilkyFrenchToast (#2)" );
		}

		// a run picked before its demo was on the board is found by its changelog id, and raced by the demo it has now.
		bool test_picked_run_gets_a_demo( ) {
			boards_rig_t rig;

			if( !rig.start( ) )
				return false;

			auto board = changelog_board( 20 );
			put_board( rig, "sp_a1_intro3", board );
			const bool picked = rig.m_boards.compare( "sp_a1_intro3", 1 ) &&
			                    keeps( rig, "sp_a1_intro3 new 0 7001\n" ) && restart( rig );
			board[ 1 ].m_runners[ 0 ].m_demo_id = 901;
			put_board( rig, "sp_a1_intro3", board );

			char       demo[ 512 ]{ };
			const bool raced = wait_until( rig.m_boards, [ & ] {
				return rig.m_boards.run_demo( "sp_a1_intro3", timer::comparison_t::board_run, robot_t::none, demo,
				                              sizeof( demo ) ) == boards::run_status_t::ready;
			} );

			return picked && compares( rig, "sp_a1_intro3", "runner 2 (#2)" ) && raced &&
			       std::strstr( demo, "board_901.dem" ) != nullptr;
		}

		// a run without ids is compared until the client closes, whatever the board has then; nothing would find it
		// after a start, so the chamber keeps no pick.
		bool test_picked_run_without_ids( ) {
			boards_rig_t rig;

			if( !rig.start( ) )
				return false;

			// the third run has a demo, the second no id at all.
			put_board( rig, "sp_a1_intro3", long_board( 20 ) );
			const bool kept = rig.m_boards.compare( "sp_a1_intro3", 2 ) && keeps( rig, "sp_a1_intro3 new 502 0\n" );
			const bool lost = rig.m_boards.compare( "sp_a1_intro3", 1 ) && keeps( rig, "" );

			put_board( rig, "sp_a1_intro3", long_board( 1 ) );
			const bool session = compares( rig, "sp_a1_intro3", "runner 2 (#2)" ) &&
			                     !rig.m_boards.record_stands_in( "sp_a1_intro3" );

			// the next start has the WR.
			const bool started = restart( rig );
			put_board( rig, "sp_a1_intro3", long_board( 20 ) );

			return kept && lost && session && started && compares( rig, "sp_a1_intro3", "runner 1 (WR)" );
		}

		// a coop board gives one changelog id to every partner who sent nothing in: it leads to no run, so one that
		// has nothing else isn't kept, and one that left the board isn't taken for another.
		bool test_picked_run_shared_id( ) {
			boards_rig_t rig;

			if( !rig.start( ) )
				return false;

			// three runs with that id, the last two without a demo.
			auto board = coop_board( 4, true );

			for( std::size_t place = 1; place < 4; ++place )
				board[ place ].m_runners[ 0 ].m_changelog_id = 365042;

			for( std::size_t place = 2; place < 4; ++place ) {
				board[ place ].m_runners[ 0 ].m_demo_id = 0;
				board[ place ].m_runners[ 1 ].m_demo_id = 0;
			}

			// the last one is compared, but not kept.
			put_board( rig, "mp_coop_doors", board );
			const bool session = rig.m_boards.compare( "mp_coop_doors", 3 ) &&
			                     compares( rig, "mp_coop_doors", "blue 4 & orange 4 (#4)" ) && keeps( rig, "" );

			// the one with a demo is found by it, as long as the board has it.
			const bool picked = rig.m_boards.compare( "mp_coop_doors", 1 ) && restart( rig );
			put_board( rig, "mp_coop_doors", board );
			const bool found = picked && compares( rig, "mp_coop_doors", "blue 2 & orange 2 (#2)" );
			board.erase( board.begin( ) + 1 );
			put_board( rig, "mp_coop_doors", board );

			return session && found && compares( rig, "mp_coop_doors", "blue 1 & orange 1 (WR)" );
		}

		// a damaged line is no pick: the WR stands in, the other chamber keeps its run, and the next pick writes the
		// line anew.
		bool test_damaged_picks( ) {
			boards_rig_t rig;

			if( !rig.start( ) )
				return false;

			const setting_id_t    setting = rig.m_config.find( boards::Boards::compared_setting );
			constexpr const char* damaged[]{
			    "",
			    "new",
			    "new ",
			    "new 502",
			    "new 502 7002 ",
			    "new 502 7002 1",
			    "new  502 7002",
			    "new 0502 7002",
			    "new x 7002",
			    "new 99999999999999999999 7002",
			    "new -502 -7002",
			    "new 0 0",
			    "mid 502 7002",
			    "New 502 7002",
			    "502 7002",
			};

			for( const char* ids : damaged ) {
				const std::string picks = std::string{ "sp_a1_intro3 " } + ids + "\nsp_a1_intro4 new 504 7004";
				rig.m_config.set_text( setting, picks.c_str( ) );
				const bool started = restart( rig );
				put_two_boards( rig );

				if( !started || !compares( rig, "sp_a1_intro3", "runner 1 (WR)" ) ||
				    !compares( rig, "sp_a1_intro4", "runner 5 (#5)" ) ) {
					std::printf( "  damaged: '%s'\n", ids );
					return false;
				}
			}

			return rig.m_boards.compare( "sp_a1_intro3", 2 ) &&
			       keeps( rig, "sp_a1_intro4 new 504 7004\nsp_a1_intro3 new 502 7002\n" );
		}

		// no run is compared, and none can be picked, before the chamber's board is there; the pick waits for it, also
		// for one that never comes.
		bool test_picked_run_waits( ) {
			boards_rig_t rig;

			if( !rig.start( ) )
				return false;

			// a pick works once the board arrived from the network.
			const char* map    = "sp_a2_ricochet";
			const bool  early  = rig.m_boards.compare( map, 2 );
			const bool  picked = wait_until( rig.m_boards, [ & ] { return rig.m_boards.compare( map, 2 ); } );
			put_board( rig, "sp_a1_intro4", changelog_board( 20 ) );

			if( early || !picked || !rig.m_boards.compare( "sp_a1_intro4", 4 ) || !restart( rig ) )
				return false;

			// the next start has that board in its cache, not the other's, and no network.
			rig.m_network.m_online = false;
			const bool waiting     = compares( rig, map, "" ) && !rig.m_boards.record_stands_in( map ) &&
			                     !rig.m_boards.compare( map, 0 ) && compares( rig, "sp_a1_intro4", "" );
			const bool arrived = wait_until( rig.m_boards, [ & ] {
				return rig.m_boards.entries( map ) && rig.m_boards.entries( "sp_a1_intro4" );
			} );

			return waiting && arrived && compares( rig, map, "madin (#3)" ) && compares( rig, "sp_a1_intro4", "" ) &&
			       !rig.m_boards.record_stands_in( "sp_a1_intro4" ) &&
			       keeps( rig, "sp_a2_ricochet new 146381 326011\nsp_a1_intro4 new 504 7004\n" );
		}

		// between two starts the picks are on disk, with what else the client remembers: here one for every chamber,
		// so the text is as long as it gets.
		bool test_picked_runs_on_disk( ) {
			boards_rig_t rig;

			if( !rig.start( ) )
				return false;

			// one start of the client, which has written its settings when it ends.
			{
				Config config;

				if( !config.load( rig.m_folder.path( ) ) || !restart( rig, config ) )
					return false;

				const bool saved = pick_everywhere( rig, 2 ) && config.save( );
				rig.m_boards.remove( );

				if( !saved )
					return false;
			}

			// the next one reads them.
			Config     config;
			const bool started = config.load( rig.m_folder.path( ) ) && restart( rig, config );
			bool       back{ true };

			for( const cm_map_t& chamber : cm_maps ) {
				put_board( rig, chamber.m_file, changelog_board( 5 ) );
				back = back && compares( rig, chamber.m_file, "runner 3 (#3)" );
			}

			rig.m_boards.remove( );

			return started && back &&
			       read_text( rig.m_folder.file( "state.ini" ) ).find( "sp_a1_intro3 new 502 7002" ) !=
			           std::string::npos;
		}

		constexpr test_t tests[]{
		    { "boards compare the picked run after a start", test_picked_run_returns },
		    { "boards play the picked run's partner after a start", test_picked_run_partner },
		    { "boards keep a picked run per chamber", test_picked_run_per_chamber },
		    { "boards compare the WR for a picked run off the board", test_picked_run_off_the_board },
		    { "boards ask again for a picked run off the board", test_picked_run_is_asked_for },
		    { "boards find the picked run on both boards", test_picked_run_on_both_boards },
		    { "boards race the picked run's later demo", test_picked_run_gets_a_demo },
		    { "boards keep no run without ids", test_picked_run_without_ids },
		    { "boards take no run by a shared id", test_picked_run_shared_id },
		    { "boards take no run from a damaged pick", test_damaged_picks },
		    { "boards keep the picked run while its board is out", test_picked_run_waits },
		    { "boards keep the picked runs on disk", test_picked_runs_on_disk },
		};
	}

	const add_tests_t add{ tests };
}
