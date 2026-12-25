#include "boards/board_panel.h"
#include "boards/board_runs.h"
#include "boards/boards.h"
#include "boards_test_support.h"
#include "challenge_mode/cm_finish_screen.h"
#include "cm_maps.h"
#include "events.h"
#include "leaderboard.h"
#include "run/timer.h"
#include "test_demo_files.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ticks.h"
#include "ui.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>

// when the boards ask for a run's splits, with the timer on one chamber and the browser on another.
namespace p2sr::tests {
	namespace {
		// how often the boards were asked for something.
		std::size_t times_asked( const boards_rig_t& rig, const std::string& part ) {
			const std::string& urls = rig.m_network.m_urls;
			std::size_t        times{ };

			for( std::size_t at = urls.find( part ); at != std::string::npos; at = urls.find( part, at + 1 ) )
				++times;

			return times;
		}

		// a board of one run, whose ids no other chamber's run has: changelog 8000 + number.
		void set_other_board( boards_rig_t& rig, const char* map, std::int64_t number, std::int64_t demo ) {
			auto board                               = changelog_board( 1 );
			board[ 0 ].m_runners[ 0 ].m_changelog_id = 8000 + number;
			board[ 0 ].m_runners[ 0 ].m_demo_id      = demo;
			rig.m_boards.set_board( map, board, board_status_t::ok, leaderboard::source_t::new_boards, g_board_now );
		}

		// the browser shows a chamber's board for a frame: what it says about the WR's splits.
		std::string show_board( boards_rig_t& rig, const char* map ) {
			boards::board_panel_t panel{ };
			rig.m_boards.panel( map, panel, timer::comparison_t::world_record );

			return panel.m_compare_note;
		}

		// waits until the browser says this about the WR's splits.
		bool wait_note( boards_rig_t& rig, const char* map, const char* note ) {
			return wait_until( rig.m_boards, [ & ] { return show_board( rig, map ) == note; } );
		}

		constexpr const char* demo_splits{ "2 splits from the run's demo" };

		// Ricochet, whose WR has segments, and a chamber whose WR only has a demo (900).
		bool start_two_chambers( boards_rig_t& rig ) {
			if( !rig.start( ) || !write_ricochet_set( rig.m_folder.path( ) ) ||
			    !write_walk_set( rig.m_folder.path( ), "sp_a1_intro3" ) )
				return false;

			serve_ricochet( rig );
			rig.m_network.m_demo = walking_demo( "sp_a1_intro3" );
			set_other_board( rig, "sp_a1_intro3", 0, 900 );

			return true;
		}

		// a frame of the game on Ricochet, with the other chamber in the browser: what that one says about its WR.
		std::string frame_of_both( boards_rig_t& rig, Events& events ) {
			game_state_t state{ };
			copy_text( state.m_map, "sp_a2_ricochet" );
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );

			const std::string note = show_board( rig, "sp_a1_intro3" );
			rig.m_boards.poll( );

			return note;
		}

		// both want their run for 200 frames before the first answer comes: both load, and the boards are asked once
		// for each.
		bool test_boards_two_chambers( ) {
			boards_rig_t rig;
			Events       events;
			timer::Timer timer;

			if( !start_two_chambers( rig ) || !install_timer( rig, events, timer, "sp_a2_ricochet" ) )
				return false;

			rig.m_network.m_slow = true;
			timer.set_comparison( timer::comparison_t::world_record );

			for( int frame = 0; frame < 200; ++frame ) {
				frame_of_both( rig, events );
				std::this_thread::sleep_for( std::chrono::milliseconds{ 1 } );
			}

			// the answers come.
			rig.m_network.m_slow = false;

			const bool both = wait_until( rig.m_boards, [ & ] {
				return frame_of_both( rig, events ) == demo_splits && timer.compare_split_count( ) == 4;
			} );

			// everything that went out, once the worker has stopped.
			timer.remove( );
			rig.m_leaderboard.remove( );

			const int  requests = rig.m_network.m_requests;
			const bool once     = requests == 3 && times_asked( rig, "/changelog/7000/segments" ) == 1 &&
			                  times_asked( rig, "/changelog/8000/segments" ) == 1 &&
			                  times_asked( rig, "/demos/900/file" ) == 1;
			if( !( both && once ) )
				std::printf( "  both=%d requests=%d\n", both, requests );

			return both && once;
		}

		// waits until so many requests went out.
		bool wait_sent( boards_rig_t& rig, int requests ) {
			return wait_until( rig.m_boards, [ & ] { return rig.m_network.m_requests == requests; } );
		}

		// whether the last of so many requests goes on: 50 ms are enough for the worker to see a cancel and to send the
		// next one.
		bool goes_on( const boards_rig_t& rig, int requests ) {
			std::this_thread::sleep_for( std::chrono::milliseconds{ 50 } );

			return rig.m_network.m_requests == requests;
		}

		// the browser moves on while its run is still on the way: the request goes on when the timer wants that run
		// too, and ends when nobody does.
		bool test_boards_request_moves( ) {
			boards_rig_t rig;

			if( !start_two_chambers( rig ) )
				return false;

			set_other_board( rig, "sp_a1_intro4", 1, 0 );
			rig.m_network.m_slow = true;

			// nobody else wants the first chamber's run.
			show_board( rig, "sp_a1_intro4" );
			const bool first = wait_sent( rig, 1 );
			show_board( rig, "sp_a2_ricochet" );
			const bool ended = wait_sent( rig, 2 );

			// the timer wants the second one's, so its request goes on.
			run_room_t room;
			room.ask( rig.m_boards, timer::comparison_t::world_record );
			show_board( rig, "sp_a1_intro3" );
			const bool moved     = goes_on( rig, 2 );
			rig.m_network.m_slow = false;

			const bool both = wait_until( rig.m_boards, [ & ] {
				return room.ask( rig.m_boards, timer::comparison_t::world_record ) && room.m_run.m_split_count == 4 &&
				       show_board( rig, "sp_a1_intro3" ) == demo_splits;
			} );

			rig.m_leaderboard.remove( );
			const bool once = times_asked( rig, "/changelog/7000/segments" ) == 1;

			if( !( first && ended && moved && both && once ) )
				std::printf( "  first=%d ended=%d moved=%d both=%d once=%d\n", first, ended, moved, both, once );

			return first && ended && moved && both && once;
		}

		// the timer's run stays loaded while the browser goes through more chambers than there is room for.
		bool test_boards_timer_run_stays( ) {
			boards_rig_t rig;

			if( !start_two_chambers( rig ) )
				return false;

			run_room_t room;
			const bool loaded = wait_until( rig.m_boards, [ & ] {
				return room.ask( rig.m_boards, timer::comparison_t::world_record ) && room.m_run.m_split_count == 4;
			} );

			bool shown{ true };
			for( std::size_t chamber = 0; chamber < 2 * boards::RunCache::capacity; ++chamber ) {
				const char* map = cm_maps[ chamber ].m_file;
				set_other_board( rig, map, static_cast< std::int64_t >( chamber ), 0 );

				shown = shown && wait_note( rig, map, "Final time only: the board has no demo of this run" );
			}

			// its splits are there at once.
			const bool kept = room.ask( rig.m_boards, timer::comparison_t::world_record ) &&
			                  room.m_run.m_split_count == 4;
			if( !( loaded && shown && kept ) )
				std::printf( "  loaded=%d shown=%d kept=%d\n", loaded, shown, kept );

			return loaded && shown && kept;
		}

		// p2sr_compare tells of the timer's run, and the request for the one the Board tab waits for goes on.
		bool test_boards_status_line( ) {
			boards_rig_t rig;

			if( !start_two_chambers( rig ) )
				return false;

			rig.m_network.m_slow = true;
			show_board( rig, "sp_a1_intro3" );
			const bool asked = wait_sent( rig, 1 );
			char       line[ 256 ]{ };
			const bool told      = rig.m_boards.board_run_status( "sp_a2_ricochet", timer::comparison_t::world_record, line,
			                                                      sizeof( line ) );
			const bool kept      = goes_on( rig, 1 );
			rig.m_network.m_slow = false;

			const bool came = wait_note( rig, "sp_a1_intro3", demo_splits );
			if( !( asked && told && kept && came ) )
				std::printf( "  asked=%d told=%d kept=%d came=%d\n", asked, told, kept, came );

			return asked && told && kept && came;
		}

		// the browser's panel, as the client wires it while the WR is compared against.
		void record_panel( void* context, const char* map, boards::board_panel_t& panel ) {
			static_cast< boards::Boards* >( context )->panel( map, panel, timer::comparison_t::world_record );
		}

		// the finish screen's leaderboard names no compared run, so it fetches none.
		bool test_boards_finish_leaderboard( ) {
			boards_rig_t rig;

			if( !start_two_chambers( rig ) )
				return false;

			Ui                 ui;
			Events             events;
			cm::CmFinishScreen screen;
			cm::cm_actions_t   browser{ };
			browser.m_context     = &rig.m_boards;
			browser.m_board_panel = record_panel;

			if( !screen.install( { &ui, &events, { }, &rig.m_store, browser, &rig.m_boards, nullptr } ) )
				return false;

			// Portal Gun is finished: the board's one run and the player's own are listed.
			cm::finish_input_t input{ };
			input.m_map   = "sp_a1_intro3";
			input.m_ticks = 1320;
			cm::finish_view_t view{ };
			cm::build_finish( input, view );

			const std::uint32_t revision = rig.m_boards.runs_revision( );
			const bool          listed   = screen.open( view, true ) && screen.board_count( ) == 2;
			screen.close( );

			return listed && rig.m_boards.runs_revision( ) == revision;
		}

		// who has no room for splits gets the run's time and name, and nothing is fetched for that.
		bool test_boards_time_only( ) {
			boards_rig_t rig;

			if( !start_two_chambers( rig ) )
				return false;

			const std::uint32_t revision = rig.m_boards.runs_revision( );
			timer::board_run_t  run{ };
			const bool          named = rig.m_boards.board_run( "sp_a2_ricochet", timer::comparison_t::world_record, run ) &&
			                   text_is( run.m_label, "runner 1 (WR)" ) &&
			                   run.m_ticks == ticks_from_centiseconds( 2000, default_interval_per_tick );

			rig.m_leaderboard.remove( );
			return named && rig.m_boards.runs_revision( ) == revision && rig.m_network.m_requests == 0;
		}

		// Compare on a run whose demo couldn't be downloaded asks for it again at once. the clock stands still.
		bool test_boards_compare_again( ) {
			boards_rig_t rig;

			if( !start_two_chambers( rig ) )
				return false;

			const char* map        = "sp_a1_intro3";
			const char* failed     = "Final time only: the demo couldn't be downloaded, the boards are offline";
			rig.m_network.m_online = false;
			const bool offline     = rig.m_boards.compare( map, 0 ) && wait_note( rig, map, failed );
			rig.m_network.m_online = true;

			return offline && rig.m_boards.compare( map, 0 ) && wait_note( rig, map, demo_splits );
		}

		// the boards switched off and on: a run that was on its way is asked for again at once. the clock stands still.
		bool test_boards_switched_on( ) {
			boards_rig_t rig;

			if( !start_two_chambers( rig ) )
				return false;

			rig.m_network.m_slow = true;
			show_board( rig, "sp_a2_ricochet" );
			const bool asked = wait_sent( rig, 1 );
			rig.m_boards.set_enabled( false );
			rig.m_boards.set_enabled( true );
			rig.m_network.m_slow = false;

			return asked && wait_note( rig, "sp_a2_ricochet", "4 splits from the board" );
		}

		constexpr test_t tests[]{
		    { "boards ask once for two chambers' runs", test_boards_two_chambers },
		    { "boards keep a request someone still wants", test_boards_request_moves },
		    { "boards keep the timer's run loaded", test_boards_timer_run_stays },
		    { "boards keep the tab's run for p2sr_compare", test_boards_status_line },
		    { "boards fetch no run for the finish screen", test_boards_finish_leaderboard },
		    { "boards fetch nothing for a run's time alone", test_boards_time_only },
		    { "boards compare again after a failure", test_boards_compare_again },
		    { "boards ask again once they are switched on", test_boards_switched_on },
		};
	}

	test_table_t board_request_tests( ) noexcept {
		return make_table( tests );
	}
}
