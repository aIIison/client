#include "boards/board_import.h"
#include "boards/board_panel.h"
#include "boards/board_runs.h"
#include "boards/boards.h"
#include "boards_test_support.h"
#include "cm_maps.h"
#include "events.h"
#include "files.h"
#include "leaderboard.h"
#include "run/timer.h"
#include "screen_input.h"
#include "store.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ticks.h"
#include "triggers/triggers.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace p2sr::tests {
	namespace {
		// picking a run downloads and replays its demo on the worker, and gives the timer its splits.
		bool compare_replays_the_run( boards_rig_t& rig ) {
			// every download is a demo that walks through two splits.
			rig.m_network.m_demo = walking_demo( "sp_a1_intro3" );
			rig.m_boards.set_board( "sp_a1_intro3", long_board( 20 ), board_status_t::ok,
			                        leaderboard::source_t::new_boards, g_board_now );

			// row 2 is the third place, runner 3, with a demo; row 0 is the WR.
			split_t      splits[ 8 ]{ };
			std::int32_t ticks{ };
			const bool   chosen = rig.m_boards.compare( "sp_a1_intro3", 2 ) &&
			                    !rig.m_boards.compare( "sp_a1_intro3", 99 );

			// until the replay is done, only the final time.
			const bool pending = run_splits( rig.m_boards, "sp_a1_intro3", timer::comparison_t::board_run, ticks,
			                                 splits, 8 ) == 0 &&
			                     ticks == ticks_from_centiseconds( 2002, default_interval_per_tick );

			// then both splits, by name.
			const bool replayed = wait_until( rig.m_boards, [ & ] {
				return run_splits( rig.m_boards, "sp_a1_intro3", timer::comparison_t::board_run, ticks, splits, 8 ) ==
				       2;
			} );
			const bool times    = replayed && text_is( splits[ 0 ].m_name, "Door" ) && splits[ 0 ].m_ticks == 10 &&
			                   text_is( splits[ 1 ].m_name, "Exit" ) && splits[ 1 ].m_ticks == 20;

			// the panel names the run and marks its row.
			boards::board_panel_t panel{ };
			rig.m_boards.panel( "sp_a1_intro3", panel, timer::comparison_t::board_run );
			const bool shown = panel.m_comparing && std::strstr( panel.m_compare, "runner 3" ) &&
			                   text_is( panel.m_compare_note, "2 splits from the run's demo" ) &&
			                   panel.m_rows[ 2 ].m_compared && !panel.m_rows[ 0 ].m_compared &&
			                   !panel.m_rows[ 1 ].m_compared;

			// kept per map and run: the same run again is known at once; the WR is another run,
			// worked out by itself.
			const bool cached = rig.m_boards.compare( "sp_a1_intro3", 2 ) &&
			                    run_splits( rig.m_boards, "sp_a1_intro3", timer::comparison_t::board_run, ticks, splits,
			                                8 ) == 2;
			const bool world =
			    run_splits( rig.m_boards, "sp_a1_intro3", timer::comparison_t::world_record, ticks, splits, 8 ) == 0 &&
			    ticks == ticks_from_centiseconds( 2000, default_interval_per_tick ) && wait_until( rig.m_boards, [ & ] {
				    return run_splits( rig.m_boards, "sp_a1_intro3", timer::comparison_t::world_record, ticks, splits,
				                       8 ) == 2;
			    } );

			return chosen && pending && times && shown && cached && world;
		}

		bool says_no_splits( boards_rig_t& rig ) {
			boards::board_panel_t latest{ };
			rig.m_boards.panel( "sp_a1_intro4", latest, timer::comparison_t::board_run );

			return std::strncmp( latest.m_compare_note, "No splits recorded for this run", 31 ) == 0;
		}

		// a run without a demo, or a chamber without triggers, gives its final time only and says why.
		bool compare_gives_final_time( boards_rig_t& rig ) {
			split_t               splits[ 8 ]{ };
			std::int32_t          ticks{ };
			boards::board_panel_t panel{ };

			// a run without a demo.
			rig.m_boards.set_board( "sp_a1_intro4", long_board( 20 ), board_status_t::ok,
			                        leaderboard::source_t::new_boards, g_board_now );
			const bool no_demo = rig.m_boards.compare( "sp_a1_intro4", 1 ) &&
			                     run_splits( rig.m_boards, "sp_a1_intro4", timer::comparison_t::board_run, ticks,
			                                 splits, 8 ) == 0 &&
			                     ticks == ticks_from_centiseconds( 2001, default_interval_per_tick );
			rig.m_boards.panel( "sp_a1_intro4", panel, timer::comparison_t::board_run );
			const bool no_demo_note = text_is( panel.m_compare_note,
			                                   "Final time only: the board has no demo of this run" ) &&
			                          panel.m_rows[ 1 ].m_compared;

			// a chamber without split triggers: the demo downloads, no split replays, and the run's
			// path is what the pace measures against.
			const bool          chosen_other = rig.m_boards.compare( "sp_a1_intro4", 0 );
			const bool          no_triggers  = wait_until( rig.m_boards, [ & ] { return says_no_splits( rig ); } );
			timer::path_point_t path[ 64 ]{ };
			timer::board_run_t  walked{ };
			walked.m_splits         = splits;
			walked.m_split_capacity = 8;
			walked.m_path           = path;
			walked.m_path_capacity  = 64;

			const bool none = rig.m_boards.board_run( "sp_a1_intro4", timer::comparison_t::board_run, walked ) &&
			                  walked.m_split_count == 0 &&
			                  walked.m_ticks == ticks_from_centiseconds( 2000, default_interval_per_tick ) &&
			                  walked.m_path_count == 30 && path[ 29 ].m_ticks == 29 &&
			                  path[ 29 ].m_position.m_x == 290.0f && path[ 29 ].m_position.m_z == 0.0f &&
			                  text_is( walked.m_label, "runner 1 (#1)" );

			return no_demo && no_demo_note && chosen_other && no_triggers && none;
		}

		// Compare against this run, with a run that replays and ones that can't.
		bool test_boards_compare( ) {
			boards_rig_t rig;

			if( !rig.start( ) || !write_walk_set( rig.m_folder.path( ), "sp_a1_intro3" ) )
				return false;

			rig.m_network.m_demo = walking_demo( "sp_a1_intro3" );
			rig.m_boards.set_board( "sp_a1_intro3", long_board( 20 ), board_status_t::ok,
			                        leaderboard::source_t::new_boards, g_board_now );

			if( !compare_replays_the_run( rig ) || !compare_gives_final_time( rig ) )
				return false;

			// comparing against your PB: the panel only says what Compare does, in one plain line.
			boards::board_panel_t panel{ };
			rig.m_boards.panel( "sp_a1_intro3", panel, timer::comparison_t::personal_best );
			const bool quiet = !panel.m_comparing && !panel.m_rows[ 2 ].m_compared &&
			                   text_is( panel.m_compare, "Pick a run to race its splits." ) &&
			                   panel.m_compare_note[ 0 ] == '\0';

			return quiet;
		}

		// the timer, wired to the boards as the client does: choosing a run
		// makes the next attempt compare against its replayed splits.
		bool test_boards_compare_timer( ) {
			boards_rig_t rig;

			if( !rig.start( ) || !write_walk_set( rig.m_folder.path( ), "sp_a1_intro3" ) )
				return false;

			rig.m_network.m_demo = walking_demo( "sp_a1_intro3" );
			rig.m_boards.set_board( "sp_a1_intro3", long_board( 20 ), board_status_t::ok,
			                        leaderboard::source_t::new_boards, g_board_now );

			Events       events;
			timer::Timer timer;

			if( !install_timer( rig, events, timer, "sp_a1_intro3" ) )
				return false;

			// a run is chosen as the comparison, and replays.
			rig.m_boards.compare( "sp_a1_intro3", 2 );
			timer.set_comparison( timer::comparison_t::board_run );
			std::int32_t ticks{ };
			split_t      splits[ 2 ]{ };
			const bool   ready = wait_until( rig.m_boards, [ & ] {
                return run_splits( rig.m_boards, "sp_a1_intro3", timer::comparison_t::board_run, ticks, splits, 2 ) ==
                       2;
            } );

			// the next attempt compares against its splits.
			events.dispatch( cm_timer_start_event_t{ 0 } );
			const bool compared = ready && timer.comparison( ) == timer::comparison_t::board_run &&
			                      timer.compare_split_count( ) == 2 && timer.compare_splits( )[ 1 ].m_ticks == 20 &&
			                      timer.compare_ticks( ) == ticks_from_centiseconds( 2002, default_interval_per_tick );
			timer.remove( );

			return compared;
		}

		// the found split's ticks, or -2 when the run has none of that name.
		std::int32_t split_ticks( const split_t* splits, std::size_t count, const char* name ) {
			const split_t* found = timer::find_split( splits, count, name );
			return found ? found->m_ticks : -2;
		}

		// the shipped Doors set, as text.
		std::string doors_set_text( ) {
			return read_text( fixture_path( "../src/features/triggers/base/mp_coop_doors.triggers.json" ) );
		}

		// Doors' #1 run as the boards answer it: both players' splits, in run order.
		bool doors_wr_matches( const triggers::trigger_set_t& set ) {
			split_t                               splits[ 16 ]{ };
			const std::string                     body = fixture( "segments_370127.json" );
			std::vector< leaderboard::segment_t > today;

			const bool        parsed = leaderboard::parse_segments( body.data( ), body.size( ), today ) && today.size( ) == 9;
			const std::size_t count  = boards::match_segments( set, today.data( ), today.size( ), splits, 16 );
			const auto        at     = [ & ]( const char* name ) { return split_ticks( splits, count, name ); };

			const bool both = parsed && count == 8 && at( "Ground Blue" ) == 141 && at( "Ground Orange" ) == 149 &&
			                  at( "Portal" ) == 241 && at( "Portal Entry" ) == 262 && at( "End Trigger Blue" ) == 293 &&
			                  at( "End Trigger Orange" ) == 312 && at( "Flags Orange" ) == 371 &&
			                  at( "Flags Blue" ) == 374 && text_is( splits[ 6 ].m_name, "Flags Orange" ) &&
			                  text_is( splits[ 7 ].m_name, "Flags Blue" );

			return both;
		}

		bool doors_older_names_match( const triggers::trigger_set_t& set ) {
			split_t splits[ 16 ]{ };

			// an older category: the ground by letter, one end trigger by its
			// colour after " - ", the flags by number.
			const std::vector< leaderboard::segment_t > older{ { "Doors - Ground O", 130 },
			                                                   { "Doors - Ground B", 6 },
			                                                   { "Doors - Portal", 94 },
			                                                   { "Doors - End Trigger - Orange", 40 },
			                                                   { "Doors - End Trigger Blue", 12 },
			                                                   { "Doors - Flags 1", 50 },
			                                                   { "Doors - Flags 2", 4 } };

			const std::size_t count = boards::match_segments( set, older.data( ), older.size( ), splits, 16 );
			const auto        at    = [ & ]( const char* name ) { return split_ticks( splits, count, name ); };
			const bool        alias = count == 5 && at( "Ground Orange" ) == 130 && at( "Ground Blue" ) == 136 &&
			                   at( "Portal" ) == 230 && at( "End Trigger Orange" ) == 270 &&
			                   at( "End Trigger Blue" ) == 282 && at( "Flags Blue" ) == -2 &&
			                   at( "Flags Orange" ) == -2 && text_is( splits[ 0 ].m_name, "Ground Orange" );

			return alias;
		}

		// a run that lacks one player's split gives only the other's; renamed segments give none.
		bool doors_gaps_are_not_guessed( const triggers::trigger_set_t& set ) {
			split_t splits[ 16 ]{ };

			// a player's split the run lacks: only the other player's.
			const std::vector< leaderboard::segment_t > lone{
			    { "Doors - Ground Blue", 141 }, { "Doors - Portal", 100 }, { "Doors - End", 0 } };
			const std::size_t count = boards::match_segments( set, lone.data( ), lone.size( ), splits, 16 );
			const auto        at    = [ & ]( const char* name ) { return split_ticks( splits, count, name ); };
			const bool        half  = count == 2 && at( "Ground Blue" ) == 141 && at( "Ground Orange" ) == -2 &&
			                  at( "Portal" ) == 241;

			// renamed segments, one per split rule and the finish: no guess for a coop set, as the
			// players' order differs from run to run.
			std::vector< leaderboard::segment_t > renamed;

			for( std::size_t index = 0; index < 9; ++index )
				renamed.push_back( { "", 10 } );

			for( std::size_t index = 0; index < renamed.size( ); ++index )
				std::snprintf( renamed[ index ].m_name, sizeof( renamed[ index ].m_name ), "Old Doors - Part %zu",
				               index );

			const bool guessed = boards::match_segments( set, renamed.data( ), renamed.size( ), splits, 16 ) == 0;

			return half && guessed;
		}

		// a coop run's segments name each player's split ("Ground Blue", older "Ground B" or "<rule> - Blue");
		// "Flags 1" names no colour, so it stays missing; checkpoints match as they are, never in order.
		bool test_match_coop_segments( ) {
			triggers::trigger_set_t set;
			std::string             error;
			const std::string       text = doors_set_text( );

			if( !triggers::read_set( text.data( ), text.size( ), set, error ) )
				return false;

			return doors_wr_matches( set ) && doors_older_names_match( set ) && doors_gaps_are_not_guessed( set );
		}

		// Doors' base set as the player's own file, so the worker finds it.
		bool write_doors_set( const char* folder ) {
			triggers::trigger_set_t set;
			std::string             error;
			const std::string       text = doors_set_text( );
			const std::string       path = triggers::user_path( folder, "mp_coop_doors" );
			std::error_code         made;
			std::filesystem::create_directories( std::filesystem::u8path( path ).parent_path( ), made );

			return triggers::read_set( text.data( ), text.size( ), set, error ) &&
			       write_file( path, triggers::write_set( set ) );
		}

		bool pill_is( const timer::player_pill_t& pill, const char* name, std::int32_t ticks, std::int32_t compare ) {
			return std::strcmp( pill.m_split, name ) == 0 && pill.m_ticks == ticks && pill.m_compare == compare;
		}

		// what the timer compares against, printed when an expectation fails.
		void print_players( const timer::Timer& timer, std::initializer_list< const timer::row_players_t* > rows ) {
			for( std::size_t index = 0; index < timer.compare_player_count( ); ++index )
				std::printf( "    %s %d\n", timer.compare_player_splits( )[ index ].m_name,
				             timer.compare_player_splits( )[ index ].m_ticks );

			for( const timer::row_players_t* row : rows )
				std::printf( "    [%s] %s %d/%d, %s %d/%d\n", row->m_name, row->m_players[ 0 ].m_split,
				             row->m_players[ 0 ].m_ticks, row->m_players[ 0 ].m_compare, row->m_players[ 1 ].m_split,
				             row->m_players[ 1 ].m_ticks, row->m_players[ 1 ].m_compare );
		}

		// the WR's splits reach the timer, and an attempt compares each player with the same player.
		bool doors_wr_compares( boards_rig_t& rig, Events& events, timer::Timer& timer ) {
			timer.set_comparison( timer::comparison_t::world_record );
			std::int32_t ticks{ };
			split_t      splits[ 16 ]{ };
			const auto   read_splits = [ & ] {
                return run_splits( rig.m_boards, "mp_coop_doors", timer::comparison_t::world_record, ticks, splits,
				                     16 );
			};

			const bool        ready = wait_until( rig.m_boards, [ & ] { return read_splits( ) > 0; } );
			const std::size_t count = read_splits( );

			// the run as the boards know it: both players' splits, cumulative.
			const auto at = [ & ]( const char* name ) { return split_ticks( splits, count, name ); };

			const bool board_splits = ready && count == 8 && at( "Ground Blue" ) == 141 &&
			                          at( "Ground Orange" ) == 149 && at( "Portal" ) == 241 &&
			                          at( "Portal Entry" ) == 262 && at( "End Trigger Blue" ) == 293 &&
			                          at( "End Trigger Orange" ) == 312 && at( "Flags Orange" ) == 371 &&
			                          at( "Flags Blue" ) == 374;

			// an attempt: Orange first at the ground, then Blue; Blue alone at the end trigger so far.
			events.dispatch( cm_timer_start_event_t{ 0 } );
			timer.split( "Ground Orange", 130 );
			timer.split( "Ground Blue", 139 );
			timer.split( "Portal", 230 );
			timer.split( "Portal Entry", 250 );
			timer.split( "End Trigger Blue", 280 );

			// each row shows both players against their own split of the run.
			timer::row_players_t ground{ };
			timer::row_players_t end{ };
			timer::row_players_t flags{ };
			timer.players( "Ground", ground );
			timer.players( "End Trigger", end );
			timer.players( "Flags", flags );
			const bool both = pill_is( ground.m_players[ 0 ], "Ground Blue", 139, 141 ) &&
			                  pill_is( ground.m_players[ 1 ], "Ground Orange", 130, 149 );
			const bool one = pill_is( end.m_players[ 0 ], "End Trigger Blue", 280, 293 ) &&
			                 pill_is( end.m_players[ 1 ], "End Trigger Orange", no_time, 312 );
			const bool ahead = pill_is( flags.m_players[ 0 ], "Flags Blue", no_time, 374 ) &&
			                   pill_is( flags.m_players[ 1 ], "Flags Orange", no_time, 371 );

			const bool counted = timer.compare_player_count( ) == 6;

			if( !( board_splits && both && one && ahead && counted ) ) {
				std::printf( "  board=%d (%zu) both=%d one=%d ahead=%d counted=%d (%zu)\n", board_splits, count, both,
				             one, ahead, counted, timer.compare_player_count( ) );
				print_players( timer, { &ground, &end, &flags } );
			}

			events.dispatch( cm_timer_stop_event_t{ 290, 290, false } );

			return board_splits && both && one && ahead && counted;
		}

		// a run of an older category compares the ground per player and shows the flags muted.
		bool doors_older_compares( boards_rig_t& rig, Events& events, timer::Timer& timer,
		                           std::vector< leaderboard::board_entry_t >& board ) {
			std::int32_t         ticks{ };
			split_t              splits[ 16 ]{ };
			timer::row_players_t ground{ };
			timer::row_players_t flags{ };
			// the second run, read with an older category (changelog 371000): the ground by letter,
			// the flags by number. the flags name no colour.
			rig.m_network.m_segments =
			    R"([{"name": "Doors - Ground O", "ticks": 130}, {"name": "Doors - Ground B", "ticks": 6}, {"name": "Doors - Portal", "ticks": 94},
				{"name": "Doors - Flags 1", "ticks": 50}, {"name": "Doors - Flags 2", "ticks": 4}])";
			rig.m_network.m_segments_id              = "371000";
			board[ 1 ].m_runners[ 0 ].m_changelog_id = 371000;
			rig.m_boards.set_board( "mp_coop_doors", board, board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );
			const bool picked = rig.m_boards.compare( "mp_coop_doors", 1 );
			timer.set_comparison( timer::comparison_t::board_run );
			const bool older_ready = picked && wait_until( rig.m_boards, [ & ] {
				                         return run_splits( rig.m_boards, "mp_coop_doors",
				                                            timer::comparison_t::board_run, ticks, splits, 16 ) == 3;
			                         } );
			events.dispatch( cm_timer_start_event_t{ 1000 } );
			timer.split( "Ground Blue", 1139 );
			timer.players( "Ground", ground );
			timer.players( "Flags", flags );

			const bool older = older_ready && pill_is( ground.m_players[ 0 ], "Ground Blue", 139, 136 ) &&
			                   pill_is( ground.m_players[ 1 ], "Ground Orange", no_time, 130 ) &&
			                   flags.m_players[ 0 ].m_compare == no_time && flags.m_players[ 1 ].m_compare == no_time;
			if( !older )
				std::printf(
				    "  older: picked=%d ready=%d [%s %d/%d, %s %d/%d] [%s %d/%d, %s %d/%d]\n", picked, older_ready,
				    ground.m_players[ 0 ].m_split, ground.m_players[ 0 ].m_ticks, ground.m_players[ 0 ].m_compare,
				    ground.m_players[ 1 ].m_split, ground.m_players[ 1 ].m_ticks, ground.m_players[ 1 ].m_compare,
				    flags.m_players[ 0 ].m_split, flags.m_players[ 0 ].m_ticks, flags.m_players[ 0 ].m_compare,
				    flags.m_players[ 1 ].m_split, flags.m_players[ 1 ].m_ticks, flags.m_players[ 1 ].m_compare );

			return older;
		}

		// a coop board run as the comparison (Doors' #1, segments_370127.json): the timer compares each player's
		// split with the same player's in that run.
		bool test_boards_compare_coop( ) {
			boards_rig_t rig;

			if( !rig.start( ) || !write_doors_set( rig.m_folder.path( ) ) )
				return false;

			// the first run of the board is the WR.
			auto board                               = coop_board( 2, true );
			board[ 0 ].m_score                       = 623;
			board[ 0 ].m_runners[ 0 ].m_changelog_id = 370127;
			board[ 0 ].m_runners[ 1 ].m_changelog_id = 370125;
			rig.m_network.m_segments                 = fixture( "segments_370127.json" );
			rig.m_network.m_segments_id              = "370127";
			rig.m_boards.set_board( "mp_coop_doors", board, board_status_t::ok, leaderboard::source_t::new_boards,
			                        g_board_now );

			Events       events;
			timer::Timer timer;

			if( !install_timer( rig, events, timer, "mp_coop_doors" ) )
				return false;

			const bool current = doors_wr_compares( rig, events, timer );
			const bool older   = doors_older_compares( rig, events, timer, board );
			timer.remove( );

			return current && older;
		}

		std::vector< leaderboard::segment_t > ricochet_segments( ) {
			const std::string                     body = fixture( "segments_264232.json" );
			std::vector< leaderboard::segment_t > segments;
			leaderboard::parse_segments( body.data( ), body.size( ), segments );

			return segments;
		}

		// the Ricochet WR's segments become its four splits, cumulative, by name.
		bool ricochet_wr_matches( const triggers::trigger_set_t&               set,
		                          const std::vector< leaderboard::segment_t >& segments ) {
			split_t     splits[ 8 ]{ };
			std::size_t count = boards::match_segments( set, segments.data( ), segments.size( ), splits, 8 );

			const bool wr = count == 4 && text_is( splits[ 0 ].m_name, "Door Trigger" ) && splits[ 0 ].m_ticks == 372 &&
			                text_is( splits[ 1 ].m_name, "Cube Area" ) && splits[ 1 ].m_ticks == 560 &&
			                text_is( splits[ 2 ].m_name, "Catapult Trigger" ) && splits[ 2 ].m_ticks == 746 &&
			                text_is( splits[ 3 ].m_name, "Ending Area" ) && splits[ 3 ].m_ticks == 908;

			return wr;
		}

		// extra segments count toward the time, unreached splits are left out, renamed rules match in order,
		// all else gives nothing.
		bool ricochet_other_runs_match( const triggers::trigger_set_t&               set,
		                                const std::vector< leaderboard::segment_t >& segments ) {
			split_t splits[ 8 ]{ };

			// an older category: an extra "Portal Enter" and no "Cube Area";
			// "Door Trigger" twice counts once.
			const std::vector< leaderboard::segment_t > other{
			    { "Ricochet - Door Trigger", 370 },
			    { "Ricochet - Portal Enter", 100 },
			    { "Ricochet - Door Trigger", 1 },
			    { "Ricochet - Catapult Trigger", 280 },
			    { "Old Ricochet - Ending Area", 160 },
			    { "Flags", 70 },
			};
			std::size_t count  = boards::match_segments( set, other.data( ), other.size( ), splits, 8 );
			const bool  routed = count == 3 && text_is( splits[ 0 ].m_name, "Door Trigger" ) &&
			                    splits[ 0 ].m_ticks == 370 && text_is( splits[ 1 ].m_name, "Catapult Trigger" ) &&
			                    splits[ 1 ].m_ticks == 751 && text_is( splits[ 2 ].m_name, "Ending Area" ) &&
			                    splits[ 2 ].m_ticks == 911;

			// the capacity holds.
			const bool capped = boards::match_segments( set, segments.data( ), segments.size( ), splits, 2 ) == 2 &&
			                    splits[ 1 ].m_ticks == 560;

			// the player renamed every rule: one segment per split rule and the finish.
			triggers::trigger_set_t renamed = set;
			for( triggers::rule_t& rule : renamed.m_rules )
				rule.m_name += " (mine)";

			count            = boards::match_segments( renamed, segments.data( ), segments.size( ), splits, 8 );
			const bool order = count == 4 && text_is( splits[ 0 ].m_name, "Door Trigger (mine)" ) &&
			                   splits[ 3 ].m_ticks == 908;
			const bool unsure = boards::match_segments( renamed, segments.data( ), 3, splits, 8 ) == 0 &&
			                    boards::match_segments( set, segments.data( ), 0, splits, 8 ) == 0;

			return routed && capped && order && unsure;
		}

		// the player's own zones: the boards' segments of Propulsion Intro's #1 run are as many as the zones and the
		// finish but name other places, so a set of zones goes to the run's demo instead.
		bool own_zones_need_the_demo( const triggers::trigger_set_t& set ) {
			split_t splits[ 8 ]{ };

			triggers::trigger_set_t zones;
			zones.m_name           = "Propulsion Intro";
			zones.m_default_action = triggers::action_t::split;
			zones.m_rules.resize( 3 );
			zones.m_rules[ 0 ].m_name   = "Start";
			zones.m_rules[ 0 ].m_kind   = triggers::rule_kind_t::load;
			zones.m_rules[ 0 ].m_action = triggers::action_t::force_start;
			zones.m_rules[ 1 ].m_name   = "Ramp";
			zones.m_rules[ 1 ].m_kind   = triggers::rule_kind_t::zone;
			zones.m_rules[ 2 ].m_name   = "Drop";
			zones.m_rules[ 2 ].m_kind   = triggers::rule_kind_t::zone;
			const std::vector< leaderboard::segment_t > board{ { "Propulsion Intro - Long Shot", 358 },
			                                                   { "Propulsion Intro - Ending Portal Entry", 198 },
			                                                   { "Propulsion Intro - Flags", 117 } };

			const bool own_zones = triggers::replayable( zones ) && !triggers::replayable( set ) &&
			                       boards::match_segments( zones, board.data( ), board.size( ), splits, 8 ) == 0;

			return own_zones;
		}

		// the boards' segments become the chamber's splits.
		bool test_match_segments( ) {
			triggers::trigger_set_t set;

			if( !ricochet_set( set ) )
				return false;

			const auto segments = ricochet_segments( );

			return ricochet_wr_matches( set, segments ) && ricochet_other_runs_match( set, segments ) &&
			       own_zones_need_the_demo( set );
		}

		// a set of split rules and its stop rule, as the chambers' are.
		triggers::trigger_set_t split_set( const char* name, std::initializer_list< const char* > rules,
		                                   const char* stop ) {
			triggers::trigger_set_t set;
			set.m_name           = name;
			set.m_default_action = triggers::action_t::split;

			for( const char* rule : rules ) {
				set.m_rules.emplace_back( );
				set.m_rules.back( ).m_name = rule;
			}

			set.m_rules.emplace_back( );
			set.m_rules.back( ).m_name   = stop;
			set.m_rules.back( ).m_action = triggers::action_t::stop;

			return set;
		}

		// the golds' segments added up.
		std::int32_t golds_ticks( const std::vector< board_gold_t >& golds ) {
			std::int32_t sum{ };

			for( const board_gold_t& gold : golds )
				sum += gold.m_segment.m_ticks;

			return sum;
		}

		// a run's golds add up to its time: the segment to the finish,
		// named after the stop rule, is one of them.
		bool test_import_finish( ) {
			// Bridge Intro, changelog 357487: the set doesn't name every leg.
			const std::vector< leaderboard::segment_t > bridge{
			    { "Bridge Intro - Door Trigger", 404 },
			    { "Bridge Intro - asd", 268 },
			    { "Bridge Intro - Near Button", 44 },
			    { "Bridge Intro - Button Press", 50 },
			    { "Bridge Intro - End Wall", 252 },
			    { "Bridge Intro - Dialogue", 10 },
			    { "Bridge Intro - Flags", 83 },
			};
			std::vector< board_gold_t > golds;
			boards::import_golds( split_set( "Bridge Intro",
			                                 { "Door Trigger", "Button Press", "Cube Portal Passthrough", "End Wall" },
			                                 "Flags" ),
			                      "sp_a2_bridge_intro", bridge.data( ), bridge.size( ), golds );
			const bool single = golds.size( ) == 4 && golds_ticks( golds ) == 1111 &&
			                    golds[ 1 ].m_segment.m_ticks == 362 &&
			                    text_is( golds[ 3 ].m_segment.m_name, "Flags" ) && golds[ 3 ].m_segment.m_ticks == 93;

			// Doors, changelog 370127: its last split is the finish.
			const std::vector< leaderboard::segment_t > doors{ { "Doors - Ground Blue", 141 },
			                                                   { "Doors - Ground Orange", 8 },
			                                                   { "Doors - Portal", 92 },
			                                                   { "Doors - Portal Entry", 21 },
			                                                   { "Doors - End Trigger Blue", 31 },
			                                                   { "Doors - End Trigger Orange", 19 },
			                                                   { "Doors - Flags Orange", 59 },
			                                                   { "Doors - Flags Blue", 3 },
			                                                   { "Doors - End", 0 } };
			golds.clear( );
			boards::import_golds( split_set( "Doors",
			                                 { "Ground Blue", "Ground Orange", "Portal", "Portal Entry",
			                                   "End Trigger Blue", "End Trigger Orange", "Flags Blue", "Flags Orange" },
			                                 "End" ),
			                      "mp_coop_doors", doors.data( ), doors.size( ), golds );

			// its pairs are one checkpoint each, at 149, 312 and 374; the players' own golds
			// follow under their rules' names.
			constexpr const char*  names[]{ "Ground", "Portal", "Portal Entry", "End Trigger", "Flags", "End" };
			constexpr std::int32_t ticks[]{ 149, 241, 262, 312, 374, 374 };

			bool coop = golds.size( ) == 12 && text_is( golds[ 6 ].m_segment.m_name, "Ground Blue" ) &&
			            golds[ 6 ].m_segment.m_ticks == 141;
			std::int32_t sum{ };

			for( std::size_t index = 0; coop && index < 6; ++index ) {
				sum += golds[ index ].m_segment.m_ticks;
				coop = text_is( golds[ index ].m_segment.m_name, names[ index ] ) && sum == ticks[ index ];
			}

			return single && coop;
		}

		// the WR comes from its segments, without a download.
		bool wr_comes_from_the_board( boards_rig_t& rig, run_room_t& room ) {
			const auto& run    = room.m_run;
			const auto& splits = room.m_splits;

			const bool asked = room.ask( rig.m_boards, timer::comparison_t::world_record ) && run.m_split_count == 0 &&
			                   text_is( run.m_label, "runner 1 (WR)" ) &&
			                   run.m_ticks == ticks_from_centiseconds( 2000, default_interval_per_tick );
			const bool from_board = wait_until( rig.m_boards, [ & ] {
				return room.ask( rig.m_boards, timer::comparison_t::world_record ) && run.m_split_count == 4;
			} );
			// the boards' splits first: Ricochet's WR comes from its segments without a download; a run without
			// segments falls back to its demo, whose path paces the entity splits it can't replay.
			const bool splits_hold = from_board && text_is( splits[ 0 ].m_name, "Door Trigger" ) &&
			                         splits[ 0 ].m_ticks == 372 && text_is( splits[ 3 ].m_name, "Ending Area" ) &&
			                         splits[ 3 ].m_ticks == 908 && run.m_path_count == 0 &&
			                         rig.m_network.m_urls.find( "/changelog/7000/segments" ) != std::string::npos &&
			                         rig.m_network.m_urls.find( "/demos/" ) == std::string::npos;
			boards::board_panel_t panel{ };
			rig.m_boards.panel( "sp_a2_ricochet", panel, timer::comparison_t::world_record );
			const bool noted = text_is( panel.m_compare_note, "4 splits from the board" );

			if( !( asked && splits_hold && noted ) )
				std::printf( "  asked=%d splits=%d noted=%d note='%s'\n", asked, splits_hold, noted,
				             panel.m_compare_note );

			return asked && splits_hold && noted;
		}

		// a run without segments falls back to its demo, whose path paces the splits it can't replay.
		bool run_without_segments_uses_demo( boards_rig_t& rig, run_room_t& room ) {
			const auto& run    = room.m_run;
			const auto& points = room.m_points;

			// row 2 (changelog 7002, demo 502) has no segments on the boards.
			const std::uint32_t revision = rig.m_boards.runs_revision( );
			const bool          picked   = rig.m_boards.compare( "sp_a2_ricochet", 2 ) &&
			                    rig.m_boards.runs_revision( ) != revision;
			const bool paced    = wait_until( rig.m_boards, [ & ] {
                return room.ask( rig.m_boards, timer::comparison_t::board_run ) && run.m_path_count == 30;
            } );
			const bool fallback = paced && run.m_split_count == 0 && text_is( run.m_label, "runner 3 (#3)" ) &&
			                      rig.m_network.m_urls.find( "/changelog/7002/segments" ) != std::string::npos &&
			                      rig.m_network.m_urls.find( "/demos/502/file" ) != std::string::npos &&
			                      points[ 10 ].m_ticks == 10 && points[ 10 ].m_position.m_x == 100.0f;
			boards::board_panel_t panel{ };
			rig.m_boards.panel( "sp_a2_ricochet", panel, timer::comparison_t::board_run );
			const bool path_note = std::strncmp( panel.m_compare_note, "No splits recorded for this run", 31 ) == 0;

			if( !( picked && fallback && path_note ) )
				std::printf( "  picked=%d fallback=%d path_note=%d note='%s'\n", picked, fallback, path_note,
				             panel.m_compare_note );

			return picked && fallback && path_note;
		}

		// "Board run" with nothing picked on a chamber measures against its WR.
		bool unpicked_run_is_the_wr( boards_rig_t& rig, run_room_t& room ) {
			rig.m_boards.set_board( "sp_a1_intro3", changelog_board( 20 ), board_status_t::ok,
			                        leaderboard::source_t::new_boards, g_board_now );
			const auto& run = room.m_run;

			return rig.m_boards.board_run( "sp_a1_intro3", timer::comparison_t::board_run, room.m_run ) &&
			       text_is( run.m_label, "runner 1 (WR)" );
		}

		// the boards' splits first; a run without segments falls back to its demo.
		bool test_boards_compare_segments( ) {
			boards_rig_t rig;

			if( !rig.start( ) || !write_ricochet_set( rig.m_folder.path( ) ) )
				return false;

			serve_ricochet( rig );
			run_room_t room;

			return wr_comes_from_the_board( rig, room ) && run_without_segments_uses_demo( rig, room ) &&
			       unpicked_run_is_the_wr( rig, room );
		}

		// the timer asks for its run and a view for the WR while that is out.
		bool ask_both( boards_rig_t& rig, run_room_t& timer_room, split_t ( &view_splits )[ 8 ],
		               timer::board_run_t& view_run ) {
			view_run                  = { };
			view_run.m_splits         = view_splits;
			view_run.m_split_capacity = 8;
			const bool timer_asked    = timer_room.ask( rig.m_boards, timer::comparison_t::board_run );

			return rig.m_boards.view_run( "sp_a2_ricochet", timer::comparison_t::world_record, view_run ) &&
			       timer_asked;
		}

		// a view's comparison never replaces the run the timer waits for: the timer asks for row 2 (its demo)
		// and the view for the WR (segments) while that is out, and each gets its own run.
		bool test_boards_view_run( ) {
			boards_rig_t rig;

			if( !rig.start( ) || !write_ricochet_set( rig.m_folder.path( ) ) )
				return false;

			serve_ricochet( rig );

			run_room_t timer_room;
			split_t    view_splits[ 8 ]{ };

			const auto&        timer_run    = timer_room.m_run;
			const auto&        timer_points = timer_room.m_points;
			timer::board_run_t view_run{ };

			// asks for both runs, the timer's first.
			const auto ask = [ & ] { return ask_both( rig, timer_room, view_splits, view_run ); };

			// the timer's run (A) goes out first; the view's (B) while it is out.
			const bool picked = rig.m_boards.compare( "sp_a2_ricochet", 2 ) && ask( ) && timer_run.m_path_count == 0 &&
			                    view_run.m_split_count == 0;
			const bool both = wait_until(
			    rig.m_boards, [ & ] { return ask( ) && timer_run.m_path_count == 30 && view_run.m_split_count == 4; } );

			// each got its own.
			const bool right = both && text_is( timer_run.m_label, "runner 3 (#3)" ) && timer_run.m_split_count == 0 &&
			                   timer_points[ 10 ].m_ticks == 10 && text_is( view_run.m_label, "runner 1 (WR)" ) &&
			                   text_is( view_splits[ 0 ].m_name, "Door Trigger" ) && view_splits[ 3 ].m_ticks == 908 &&
			                   view_run.m_path_count == 0;
			if( !( picked && both && right ) )
				std::printf( "  picked=%d both=%d right=%d timer path %zu, view splits %zu\n", picked, both, right,
				             timer_run.m_path_count, view_run.m_split_count );

			return picked && both && right;
		}

		// the WR's splits from the board, and the player's time and demo.
		bool both_runs_arrived( boards_rig_t& rig, char ( &demo )[ 512 ] ) {
			split_t      splits[ 8 ]{ };
			std::int32_t wr_ticks{ };
			std::int32_t own_ticks{ };

			const std::size_t wr  = run_splits( rig.m_boards, "sp_a2_ricochet", timer::comparison_t::world_record,
			                                    wr_ticks, splits, 8 );
			const std::size_t own = run_splits( rig.m_boards, "sp_a2_ricochet", timer::comparison_t::personal_best,
			                                    own_ticks, splits, 8 );

			// the player's run has no splits.
			if( wr != 4 || own != 0 || own_ticks != ticks_from_centiseconds( 2002, default_interval_per_tick ) )
				return false;

			return rig.m_boards.run_demo( "sp_a2_ricochet", timer::comparison_t::personal_best, robot_t::none, demo,
			                              sizeof( demo ) ) == boards::run_status_t::ready;
		}

		// the player's own board run, found by their Steam ID: time and splits come beside the WR's without
		// either fetch cancelling the other, and its demo downloads for the PB ghost.
		bool test_boards_own_run( ) {
			boards_rig_t rig;

			if( !rig.start( ) || !write_ricochet_set( rig.m_folder.path( ) ) )
				return false;

			// the player is runner 3 (changelog 7002, demo 502): the boards have segments for the WR only.
			serve_ricochet( rig );
			rig.m_boards.set_steam_id( 10003ULL );

			// asked for side by side, as neither fetch may cancel the other.
			char       demo[ 512 ]{ };
			const bool fetched    = wait_until( rig.m_boards, [ & ] { return both_runs_arrived( rig, demo ); } );
			const bool demo_saved = fetched && std::filesystem::exists( std::filesystem::u8path( demo ) ) &&
			                        rig.m_network.m_urls.find( "/changelog/7002/segments" ) != std::string::npos &&
			                        rig.m_network.m_urls.find( "/demos/502/file" ) != std::string::npos;

			// a ghost racing the WR gets the WR's demo, another run's, the same way; best segments race no board run.
			char       wr_demo[ 512 ]{ };
			const bool wr = wait_until( rig.m_boards,
			                            [ & ] {
				                            return rig.m_boards.run_demo( "sp_a2_ricochet",
				                                                          timer::comparison_t::world_record,
				                                                          robot_t::none, wr_demo, sizeof( wr_demo ) ) ==
				                                   boards::run_status_t::ready;
			                            } ) &&
			                std::strcmp( wr_demo, demo ) != 0 &&
			                rig.m_network.m_urls.find( "/demos/500/file" ) != std::string::npos &&
			                rig.m_boards.run_demo( "sp_a2_ricochet", timer::comparison_t::best_segments, robot_t::none,
			                                       wr_demo, sizeof( wr_demo ) ) == boards::run_status_t::unknown;

			// someone not on the board has no run there.
			split_t      own_splits[ 8 ]{ };
			std::int32_t own_ticks{ };
			rig.m_boards.set_steam_id( 99999ULL );
			const bool none = run_splits( rig.m_boards, "sp_a2_ricochet", timer::comparison_t::personal_best, own_ticks,
			                              own_splits, 8 ) == 0 &&
			                  own_ticks == no_time &&
			                  rig.m_boards.run_demo( "sp_a2_ricochet", timer::comparison_t::personal_best,
			                                         robot_t::none, demo,
			                                         sizeof( demo ) ) == boards::run_status_t::unknown;

			if( !( fetched && demo_saved && wr && none ) )
				std::printf( "  fetched=%d demo=%d wr=%d none=%d\n", fetched, demo_saved, wr, none );

			return fetched && demo_saved && wr && none;
		}

		// your PB is your board run and the set your own zones: the boards' segments name other rules that
		// would fit in order, so the run's demo replays the zones for their ticks.
		bool test_boards_own_zones( ) {
			boards_rig_t rig;

			if( !rig.start( ) || !write_walk_set( rig.m_folder.path( ), "sp_a1_intro3" ) )
				return false;

			// the player is runner 3 (changelog 7002, demo 502); the boards have segments with other names.
			rig.m_network.m_segments =
			    R"([{"name": "Walk - Long Shot", "ticks": 5}, {"name": "Walk - Ending Portal Entry", "ticks": 20}, {"name": "Walk - Flags", "ticks": 4}])";
			rig.m_network.m_segments_id = "7002";
			rig.m_network.m_demo        = walking_demo( "sp_a1_intro3" );
			rig.m_boards.set_steam_id( 10003ULL );
			rig.m_boards.set_board( "sp_a1_intro3", changelog_board( 20 ), board_status_t::ok,
			                        leaderboard::source_t::new_boards, g_board_now );

			// so the run's demo replays the zones.
			split_t      splits[ 8 ]{ };
			std::int32_t ticks{ };
			const bool   replayed = wait_until( rig.m_boards, [ & ] {
                return run_splits( rig.m_boards, "sp_a1_intro3", timer::comparison_t::personal_best, ticks, splits,
				                     8 ) == 2;
            } );
			const bool   crossed  = replayed && text_is( splits[ 0 ].m_name, "Door" ) && splits[ 0 ].m_ticks == 10 &&
			                     text_is( splits[ 1 ].m_name, "Exit" ) && splits[ 1 ].m_ticks == 20 &&
			                     rig.m_network.m_urls.find( "/changelog/7002/segments" ) != std::string::npos &&
			                     rig.m_network.m_urls.find( "/demos/502/file" ) != std::string::npos;

			if( !crossed )
				std::printf( "  replayed=%d %s %d, %s %d\n", replayed, splits[ 0 ].m_name, splits[ 0 ].m_ticks,
				             splits[ 1 ].m_name, splits[ 1 ].m_ticks );

			return crossed;
		}

		// a tick of a coop demo's host, walking a unit per server tick from tick 150.
		void add_walking_tick( std::vector< std::uint8_t >& bytes, std::int32_t tick, std::int32_t command ) {
			// a host's packet is on the tick after its last command.
			const std::int32_t server = command + 1;
			add_tick_command( bytes, tick, command );
			coop_packet_t packet{ };
			packet.m_tick        = tick;
			packet.m_server_tick = static_cast< std::uint32_t >( server );
			packet.m_origin      = { static_cast< float >( std::max( server - 150, 0 ) ), 0.0f, 0.0f };
			packet.m_conditions  = -1;

			if( server == 161 )
				packet.m_seconds = 11.0f / 60.0f;

			add_coop_packet( bytes, packet );
		}

		// is the split within a tick of the one wanted?
		bool within_a_tick( std::int32_t ticks, std::int32_t wanted ) {
			return ticks >= wanted - 1 && ticks <= wanted + 1;
		}

		// a coop board run's splits are on the run's clock: blue's demo of a 300 tick run skips 20 ticks and ends
		// 15 after the finish. walking a unit a tick reaches Door at 90 and Exit at 190, not 14 ticks early. the demo has a
		// console line of that many letters.
		bool coop_splits_right( std::size_t letters ) {
			const TempFolder folder{ "boards_coop_splits" };
			if( !write_walk_set( folder.path( ), "mp_coop_laser_2" ) )
				return false;

			// a coop demo: the run's start, then the host's ticks with a gap for what the demo skips.
			std::vector< std::uint8_t > bytes = demo_bytes( "mp_coop_laser_2", 400 );
			add_coop_start( bytes, 0 );
			add_frame( bytes, sdk::dem_consolecmd, 0 );
			add_int( bytes, static_cast< std::int32_t >( letters ) );
			bytes.insert( bytes.end( ), letters, ' ' );

			for( std::int32_t tick = 0; tick < 140; ++tick )
				add_walking_tick( bytes, tick, tick + 100 );

			for( std::int32_t tick = 160; tick + 81 <= 465; ++tick )
				add_walking_tick( bytes, tick, tick + 80 );

			add_frame( bytes, sdk::dem_stop, 385 );
			const std::string path = std::string{ folder.path( ) } + "/coop.dem";
			if( !write_file( path, std::string( bytes.begin( ), bytes.end( ) ) ) )
				return false;

			// replayed against the walked set, on the run's clock of 300 ticks.
			split_t               splits[ 4 ]{ };
			boards::demo_replay_t demo{ };
			demo.m_path        = path.c_str( );
			demo.m_user_data   = folder.path( );
			demo.m_map         = "mp_coop_laser_2";
			demo.m_final_ticks = 300;
			demo.m_splits      = splits;
			demo.m_capacity    = 4;

			boards::replayed_run_t     run;
			const boards::run_status_t status = boards::replay_demo( demo, run );

			const bool timed = status == boards::run_status_t::ready && run.m_count == 2 && run.m_start == 150 &&
			                   text_is( splits[ 0 ].m_name, "Door" ) && within_a_tick( splits[ 0 ].m_ticks, 90 ) &&
			                   text_is( splits[ 1 ].m_name, "Exit" ) && within_a_tick( splits[ 1 ].m_ticks, 190 );
			if( !timed )
				std::printf( "  status=%d count=%zu start=%d Door %d Exit %d\n", static_cast< int >( status ),
				             run.m_count, run.m_start, splits[ 0 ].m_ticks, splits[ 1 ].m_ticks );

			return timed;
		}

		bool test_coop_demo_splits( ) {
			return coop_splits_right( 1 );
		}

		// a demo can be larger than the other files that the client reads whole.
		bool test_large_demo_splits( ) {
			return coop_splits_right( max_read_size );
		}

		// the run at a place of Ricochet's board.
		boards::run_key_t ricochet_run( std::int64_t place ) {
			boards::run_key_t key{ };
			key.m_map       = static_cast< std::int32_t >( find_cm_map( "sp_a2_ricochet" ) - cm_maps );
			key.m_demo      = 500 + place;
			key.m_source    = leaderboard::source_t::new_boards;
			key.m_changelog = 7000 + place;

			return key;
		}

		// hands the reader the first runs of Ricochet's board, by turns the segments of one and the demo of one: whether
		// it takes them all.
		bool queue_runs( boards::RunReader& reader, boards::RunCache& cache, const std::string& demo, std::int64_t runs ) {
			bool all{ true };

			for( std::int64_t place = 0; place < runs; ++place ) {
				const boards::run_key_t key      = ricochet_run( place );
				auto                    segments = ricochet_segments( );
				std::string             path     = demo;

				// the boards keep a run in the cache from when they ask for it.
				cache.take( key );
				const bool queued = place % 2 == 0 ? reader.match( key, segments ) : reader.read( key, path, no_time );
				all               = all && queued;
			}

			return all;
		}

		// waits for the reader's next run, as the game thread does each frame: whether it is this place's, with what its
		// segments or its demo give.
		bool next_run_is( boards::RunReader& reader, boards::RunCache& cache, std::int64_t place ) {
			boards::run_key_t key{ };
			bool              done{ };

			for( int attempt = 0; attempt < 500 && !done; ++attempt ) {
				done = reader.take( cache, key );

				if( !done )
					std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
			}

			const boards::cached_run_t* run = cache.find( ricochet_run( place ) );
			if( !done || !run || !same_run( key, run->m_key ) )
				return false;

			// no demo replays Ricochet's splits, so that one gives its path.
			if( place % 2 == 0 )
				return run->m_status == boards::run_status_t::ready && run->m_splits.size( ) == 4;

			return run->m_status == boards::run_status_t::path_only && run->m_path.size( ) == 30;
		}

		// any number of runs wait for the reader and are done in order. one that left the cache meanwhile is dropped, and
		// pushes none of the others out.
		bool test_reader_queue( ) {
			const TempFolder  folder{ "boards_reader" };
			const std::string demo = folder.file( "walk.dem" );
			boards::RunReader reader;
			boards::RunCache  cache;

			if( !write_ricochet_set( folder.path( ) ) || !write_file( demo, walking_demo( "sp_a2_ricochet" ) ) ||
			    !reader.start( folder.path( ) ) )
				return false;

			// four runs more than the cache keeps, so the first four are gone from it.
			constexpr std::int64_t gone{ 4 };
			constexpr std::int64_t runs{ gone + static_cast< std::int64_t >( boards::RunCache::capacity ) };
			bool                   right = queue_runs( reader, cache, demo, runs );

			for( std::int64_t place = gone; place < runs; ++place )
				right = right && next_run_is( reader, cache, place );

			const bool empty = reader.pending( ) == 0;

			// stopped while runs wait, it keeps none.
			right = queue_runs( reader, cache, demo, gone ) && right;
			reader.stop( );

			return right && empty && reader.pending( ) == 0;
		}

		constexpr test_t tests[]{
		    { "boards compare against a run", test_boards_compare },
		    { "boards coop demo splits on the run's clock", test_coop_demo_splits },
		    { "boards splits of a large demo", test_large_demo_splits },
		    { "boards compare feeds the timer", test_boards_compare_timer },
		    { "boards compare a coop run per player", test_boards_compare_coop },
		    { "boards match the boards' segments", test_match_segments },
		    { "boards match a coop run's segments", test_match_coop_segments },
		    { "boards import the finish segment", test_import_finish },
		    { "boards compare with the boards' splits", test_boards_compare_segments },
		    { "boards view run", test_boards_view_run },
		    { "boards own run", test_boards_own_run },
		    { "boards own zones replay the run's demo", test_boards_own_zones },
		    { "boards reader takes any number of runs", test_reader_queue },
		};
	}

	test_table_t board_compare_tests( ) noexcept {
		return make_table( tests );
	}
}
