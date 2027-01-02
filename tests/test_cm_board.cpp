#include "boards/board_panel.h"
#include "boards/boards.h"
#include "boards_test_support.h"
#include "challenge_mode/chamber_panel.h"
#include "challenge_mode/cm_model.h"
#include "challenge_mode/cm_screen.h"
#include "cm_maps.h"
#include "cm_test_support.h"
#include "elements/row_window.h"
#include "private_member.h"
#include "run/timer.h"
#include "screen_input.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"

#include <cstdint>
#include <cstring>
#include <ctime>
#include <string>

namespace p2sr::tests {
	namespace {
		// the boards let in no answer while the browser lists times.
		bool boards::Boards::* g_hold{ };

		// one run of 10.00 on the map's board.
		void answer( cm_rig_t& rig, const char* map ) {
			leaderboard::board_entry_t run{ };
			run.m_rank         = 1;
			run.m_score        = 1000;
			run.m_runner_count = 1;

			rig.set_board( map, { run } );
		}

		// the browser lists a chapter's times once all of them are in, and none
		// changes after that; the chapters beside it are asked for then.
		bool test_cm_waits( ) {
			// the network answers nothing, so every chamber that is asked for waits.
			fake_boards_network_t network;
			network.m_slow = true;

			cm_rig_t rig;
			if( !rig.open_store( ) || !rig.start_boards( network ) || !rig.install( ) || !rig.m_browser.open( ) )
				return false;

			// until the chapter's times are in, nothing shows, and the chapters beside it aren't asked for.
			const bool& hold    = rig.m_boards.*g_hold;
			const auto  waits   = [] { return in_browser( "waiting" ) == "1"; };
			const bool  waiting = waits( ) && !hold && !rig.m_boards.pending( "sp_a2_laser_intro" );

			// times arrive, then the last chamber's: only then does the chapter show.
			rig.m_game.m_state.m_loading = true;

			for( const cm_map_t& map : cm_maps ) {
				if( cm::in_chapter( map, 0 ) && std::strcmp( map.m_file, "sp_a1_intro7" ) != 0 )
					answer( rig, map.m_file );
			}

			rig.m_client.frame( );
			const bool still = waits( ) && !rig.m_boards.pending( "sp_a2_laser_intro" );
			answer( rig, "sp_a1_intro7" );
			rig.m_client.frame( );
			const bool listed = !waits( ) && hold &&
			                    text_is( ( rig.m_browser.*g_rows )[ 0 ].m_world_record, "10.00" ) &&
			                    rig.m_boards.pending( "sp_a2_laser_intro" );

			// nothing is asked or built while nothing changes: the panel is built with every look at the boards.
			( rig.m_panel.*g_detail ).m_name[ 0 ] = '?';
			rig.built_again( );
			rig.m_client.frame( );
			const bool idle = !rig.built_again( ) && ( rig.m_panel.*g_detail ).m_name[ 0 ] == '?';

			// a known chapter shows at once; closing lets everything in.
			for( const cm_map_t& map : cm_maps ) {
				if( cm::in_chapter( map, 1 ) )
					answer( rig, map.m_file );
			}

			rig.m_browser.select_chapter( 1 );
			const bool known = !waits( ) && hold;
			rig.m_browser.close( );
			const bool closed = !hold;

			return all_checks( "browser waits", { waiting, still, listed, idle, known, closed } );
		}

		// which of a row's buttons has the keys.
		bool on_button( cm::board_button_t button ) {
			return in_browser( "board_button" ) == std::to_string( static_cast< int >( button ) );
		}

		// the demo with that number was asked for, and its download is over.
		bool asked_for_demo( cm_rig_t& rig, const fake_boards_network_t& network, int demo ) {
			return rig.m_boards.downloading( ) && rig.download_ends( ) &&
			       network.m_urls.find( "/demos/" + std::to_string( demo ) + "/" ) != std::string::npos;
		}

		// the timer races the run at that place of Container Ride's board, which was picked there.
		bool races_place( cm_rig_t& rig, std::int32_t place ) {
			return rig.m_timer.comparison( ) == timer::comparison_t::board_run &&
			       !rig.m_boards.record_stands_in( "sp_a1_intro1" ) &&
			       rig.m_boards.compared_place( "sp_a1_intro1", timer::comparison_t::board_run ) == place;
		}

		// Tab focuses the player's own run; Left and Right walk each player's buttons, then Compare.
		bool keys_walk_the_coop_row( cm_rig_t& rig ) {
			cm::CmScreen& screen = rig.m_browser;
			screen.key( ui_key::tab );
			const bool watch_first = on_button( cm::board_button_t::watch );
			screen.key( ui_key::right );
			const bool watch_partner = on_button( cm::board_button_t::watch_partner );
			screen.key( ui_key::right );
			const bool compare = on_button( cm::board_button_t::compare );
			screen.key( ui_key::enter );
			const bool pressed = races_place( rig, 0 );

			return all_checks( "coop row", { watch_first, watch_partner, compare, pressed } );
		}

		// the browser's Board tab, rebuilt when the boards answer; its buttons go to the client. a coop row has
		// Watch per player and one Compare.
		bool test_cm_board_coop_players( ) {
			fake_boards_network_t network;
			network.m_online = false;

			cm_rig_t rig;
			if( !rig.open_store( ) || !rig.m_client.start< timer::Timer >( ) || !rig.start_boards( network, 300010 ) )
				return false;

			rig.set_board( "sp_a1_intro1", coop_board( 4, true ) );

			if( !rig.install( ) || !rig.m_browser.open( ) )
				return false;

			// the board tab shows the four runs, with both players' demos.
			const boards::board_panel_t& rows  = rig.m_panel.*g_panel_board;
			const boards::board_row_t&   first = rows.m_rows[ 0 ];

			const bool listed = in_browser( "panel_tab" ) == "1" && rows.m_count == 4 && first.m_coop &&
			                    first.m_has_demo[ 0 ] && first.m_has_demo[ 1 ];

			// each player's buttons pass that player.
			const bool each = rig.m_panel.watch_run( 1, 1 ) && asked_for_demo( rig, network, 703 );
			const bool keys = keys_walk_the_coop_row( rig );

			return all_checks( "coop board", { listed, each, keys } );
		}

		// where a place of the board lies in the window of it that is bound.
		std::int32_t window_slot( std::int32_t place ) {
			return row_window_slot( place, static_cast< std::int32_t >( boards::max_window_rows ) );
		}

		// the keys are on the buttons of that place's row.
		bool on_row( std::int32_t place ) {
			return in_browser( "panel_focus" ) ==
			       std::to_string( static_cast< std::int32_t >( cm::panel_focus_t::board_row ) + place );
		}

		// the keyboard moves onto the rows' buttons and presses them.
		bool keys_press_row_buttons( cm_rig_t& rig, const fake_boards_network_t& network ) {
			cm::CmScreen& screen = rig.m_browser;
			screen.key( ui_key::tab );
			const bool own = on_row( 141 ) && on_button( cm::board_button_t::compare );
			screen.key( ui_key::down );
			screen.key( ui_key::left );
			screen.key( ui_key::enter );
			const bool pressed = on_row( 142 ) && on_button( cm::board_button_t::watch ) &&
			                     asked_for_demo( rig, network, 642 );
			screen.key( ui_key::up );
			screen.key( ui_key::left );
			const bool no_demo = on_row( 141 ) && on_button( cm::board_button_t::compare );

			return all_checks( "row buttons", { own, pressed, no_demo } );
		}

		// WR, a scroll far down and My PB: the window follows, and a row scrolled away is bound again.
		bool window_follows_the_focus( cm_rig_t& rig ) {
			const boards::board_panel_t& board = rig.m_panel.*g_panel_board;
			rig.m_panel.jump_board( true );
			const bool at_top = board.m_first == 0 && board.m_rows[ 0 ].m_entry == 0;
			rig.m_panel.show_window( 250 );
			const bool scrolled = board.m_first == 250 && board.m_rows[ window_slot( 250 ) ].m_entry == 250;
			rig.m_browser.key( ui_key::enter );
			const bool rebound = board.m_first <= 141 &&
			                     141 < board.m_first + static_cast< std::int32_t >( board.m_count ) &&
			                     races_place( rig, 141 );
			rig.m_panel.jump_board( false );
			const bool own_place = board.m_rows[ window_slot( 141 ) ].m_you;

			return all_checks( "row window", { at_top, scrolled, rebound, own_place } );
		}

		// Shift+Tab from the board and Escape give the keys back.
		bool keys_leave_the_rows( cm_rig_t& rig ) {
			const auto left = [ & ] {
				return in_browser( "panel_focus" ) == std::to_string( static_cast< int >( cm::panel_focus_t::none ) ) &&
				       rig.m_browser.showing( );
			};

			rig.m_browser.key( ui_key::tab, true );
			const bool by_tab = left( );
			rig.m_browser.key( ui_key::tab );
			rig.m_browser.key( ui_key::escape );

			return all_checks( "rows left", { by_tab, left( ) } );
		}

		// the tab shows the window of the board around the player, and its buttons go to the client.
		bool board_tab_shows_and_acts( cm_rig_t& rig, const fake_boards_network_t& network ) {
			// the table has the WR; the panel opens on the board, and B shows the runs and the board in turn.
			const boards::board_panel_t& board = rig.m_panel.*g_panel_board;
			const bool                   table = in_browser( "selected" ) == "0" &&
			                   text_is( ( rig.m_browser.*g_rows )[ 0 ].m_world_record, "20.00" ) &&
			                   in_browser( "rank" ) == "#142" && in_browser( "panel_tab" ) == "1";
			rig.m_browser.key( ui_key::b );
			const bool runs = in_browser( "panel_tab" ) == "0" && board.m_count == 0;
			rig.m_browser.key( ui_key::b );

			// the whole board scrolls: it opens with the window around the player's place.
			const bool window =
			    in_browser( "panel_tab" ) == "1" && board.m_count == boards::max_window_rows && board.m_total == 300 &&
			    board.m_own == 141 &&
			    board.m_first == row_window_around( 300, static_cast< std::int32_t >( boards::max_window_rows ), 141 ) &&
			    board.m_rows[ window_slot( 141 ) ].m_you;

			const bool watched  = rig.m_panel.watch_run( 12, 0 ) && asked_for_demo( rig, network, 512 );
			const bool compared = rig.m_panel.compare_run( 2 ) && races_place( rig, 2 );
			const bool refused  = !rig.m_panel.compare_run( -1 ) && races_place( rig, 2 );

			return all_checks( "board tab", { table, runs, window, watched, compared, refused } );
		}

		// a newer answer is picked up at the next frame.
		bool board_picks_up_answers( cm_rig_t& rig ) {
			auto quicker         = long_board( 300 );
			quicker[ 0 ].m_score = 1500;
			rig.m_boards.set_board( "sp_a1_intro1", quicker, board_status_t::stale, leaderboard::source_t::new_boards,
			                        static_cast< std::int64_t >( std::time( nullptr ) ) - 7200 );
			rig.m_game.m_state.m_loading = true;
			rig.m_client.frame( );

			return text_is( ( rig.m_browser.*g_rows )[ 0 ].m_world_record, "15.00" ) &&
			       in_browser( "board_note" ).find( "2 h ago" ) != std::string::npos;
		}

		// the open tab and the chamber shown are remembered across closing the browser.
		bool board_tab_is_remembered( cm_rig_t& rig ) {
			cm::CmScreen&                screen = rig.m_browser;
			const boards::board_panel_t& board  = rig.m_panel.*g_panel_board;
			screen.key( ui_key::b );
			const bool back = in_browser( "panel_tab" ) == "0";

			// the runs and the board take turns.
			rig.m_panel.show_board( true );
			const bool swapped = in_browser( "panel_tab" ) == "1" && board.m_count > 0;
			rig.m_panel.show_board( false );
			const bool runs = in_browser( "panel_tab" ) == "0" && board.m_count == 0;

			// the open tab is remembered: the browser opens on the board again.
			rig.m_panel.show_board( true );
			screen.remove( );
			screen.install( );
			const bool remembered = screen.open( ) && in_browser( "panel_tab" ) == "1";

			// and so is the chamber it showed, played or not.
			screen.select_chamber( 2 );
			screen.close( );
			const bool browsed = screen.open( ) && in_browser( "selected" ) == "2";

			return all_checks( "remembered tab", { back, swapped, runs, remembered, browsed } );
		}

		bool test_cm_board_tab( ) {
			fake_boards_network_t network;
			network.m_online = false;

			cm_rig_t rig;
			if( !rig.open_store( ) || !rig.m_client.start< timer::Timer >( ) || !rig.start_boards( network, 1000142 ) )
				return false;

			rig.m_boards.set_board( "sp_a1_intro1", long_board( 300 ), board_status_t::ok,
			                        leaderboard::source_t::new_boards, static_cast< std::int64_t >( std::time( nullptr ) ) );

			if( !rig.install( ) || !rig.m_browser.open( ) )
				return false;

			const bool acted = board_tab_shows_and_acts( rig, network );

			// the keyboard reaches the rows' buttons, from the player's row on.
			const bool rows_pressed  = keys_press_row_buttons( rig, network );
			const bool rows_followed = window_follows_the_focus( rig );
			const bool rows_left     = keys_leave_the_rows( rig );

			const bool rebuilt = board_picks_up_answers( rig );

			return all_checks( "board tab test", { acted, rows_pressed, rows_followed, rows_left, rebuilt } ) &&
			       board_tab_is_remembered( rig );
		}

		constexpr test_t tests[]{
		    { "boards cm board tab", test_cm_board_tab },
		    { "boards cm board coop players", test_cm_board_coop_players },
		    { "cm browser waits for its times", test_cm_waits },
		};
	}

	template struct private_member_t< g_hold, &boards::Boards::m_hold >;

	const add_tests_t add{ tests };
}
