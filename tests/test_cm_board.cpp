#include "boards/board_panel.h"
#include "boards/boards.h"
#include "challenge_mode/cm_screen.h"
#include "config.h"
#include "events.h"
#include "leaderboard.h"
#include "elements/row_window.h"
#include "store.h"
#include "test_support.h"
#include "tests.h"
#include "screen_input.h"
#include "triggers/triggers.h"
#include "ui.h"
#include "boards_test_support.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>

namespace p2sr::tests {
	namespace {
		// the board times the test hands the browser, and what it asked and held.
		struct waiting_board_t {
			std::int32_t  m_record{ no_time };
			bool          m_pending{ true };
			bool          m_hold{ };
			std::uint32_t m_revision{ 1 };
			std::string   m_asked;
		};

		bool waiting_board_entry( void* context, const char* map, cm::board_entry_t& entry ) {
			auto& from = *static_cast< waiting_board_t* >( context );
			from.m_asked += std::string{ map } + ";";
			entry = { from.m_record, 0 };

			return from.m_record != no_time;
		}

		bool waiting_board_pending( void* context, const char* map, bool ) {
			// the chapter's last chamber answers last.
			return static_cast< waiting_board_t* >( context )->m_pending && std::strcmp( map, "sp_a1_intro7" ) == 0;
		}

		void waiting_board_hold( void* context, bool hold ) {
			static_cast< waiting_board_t* >( context )->m_hold = hold;
		}

		std::uint32_t waiting_board_revision( void* context ) {
			return static_cast< waiting_board_t* >( context )->m_revision;
		}

		// the browser lists a chapter's times once all of them are in, and none
		// changes after that; the chapters beside it are asked for then.
		bool test_cm_waits( ) {
			Ui         ui;
			Events     events;
			TempFolder folder{ "cm_waits" };
			Store      store;

			if( !store.open( folder.path( ) ) )
				return false;

			waiting_board_t  board;
			cm::cm_actions_t actions{ };
			actions.m_context        = &board;
			actions.m_board          = waiting_board_entry;
			actions.m_board_pending  = waiting_board_pending;
			actions.m_board_hold     = waiting_board_hold;
			actions.m_board_revision = waiting_board_revision;

			cm::CmScreen            screen;
			cm::CmScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_store   = &store;
			sources.m_events  = &events;
			sources.m_actions = actions;

			// until the chapter's times are in, nothing shows, and the chapters beside it aren't asked for.
			if( !screen.install( sources ) || !screen.open( ) )
				return false;

			const bool waiting = screen.waiting( ) && !board.m_hold &&
			                     board.m_asked.find( "sp_a2_laser_intro;" ) == std::string::npos;

			// a time arrives, then the last chamber's: only then does the chapter show.
			game_state_t state{ };
			state.m_loading  = true;
			const auto frame = [ & ] { events.dispatch( frame_event_t{ 0, 0.0f, &state } ); };
			board.m_record   = 600;
			++board.m_revision;
			frame( );
			const bool still = screen.waiting( );
			board.m_pending  = false;
			++board.m_revision;
			frame( );
			const bool shown = !screen.waiting( ) && board.m_hold &&
			                   std::strcmp( screen.rows( )[ 0 ].m_world_record, "10.00" ) == 0 &&
			                   board.m_asked.find( "sp_a2_laser_intro;" ) != std::string::npos;

			// nothing is asked or built while nothing changes.
			const std::uint32_t builds = screen.builds( );
			board.m_asked.clear( );
			frame( );
			const bool idle = screen.builds( ) == builds && board.m_asked.empty( );

			// a known chapter shows at once; closing lets everything in.
			screen.select_chapter( 1 );
			const bool known = !screen.waiting( ) && board.m_hold;
			screen.close( );
			const bool closed = !board.m_hold;
			screen.remove( );
			store.close( );

			return waiting && still && shown && idle && known && closed;
		}

		// what the browser asked of the client on a coop board.
		struct coop_log_t {
			boards::Boards*     m_boards;
			std::string         m_log;
			cm::partner_ready_t m_ready;
		};

		void coop_board_panel( void* context, const char* map, boards::board_panel_t& panel ) {
			static_cast< coop_log_t* >( context )->m_boards->panel( map, panel );
		}

		bool coop_watch_run( void* context, const char*, std::int32_t row, std::int32_t runner ) {
			static_cast< coop_log_t* >( context )->m_log += "watch:" + std::to_string( row ) + ":" +
			                                                std::to_string( runner ) + ";";

			return true;
		}

		bool coop_watch_video( void* context, const char*, std::int32_t row, std::int32_t runner ) {
			static_cast< coop_log_t* >( context )->m_log += "video:" + std::to_string( row ) + ":" +
			                                                std::to_string( runner ) + ";";

			return true;
		}

		bool coop_compare_run( void* context, const char*, std::int32_t row ) {
			static_cast< coop_log_t* >( context )->m_log += "compare:" + std::to_string( row ) + ";";
			return true;
		}

		std::uint32_t coop_board_revision( void* context ) {
			return static_cast< coop_log_t* >( context )->m_boards->revision( );
		}

		cm::partner_ready_t coop_partner_ready( void* context, const char*, std::int64_t demo ) {
			auto* log = static_cast< coop_log_t* >( context );
			log->m_log += "ready?" + std::to_string( demo ) + ";";

			return log->m_ready;
		}

		bool coop_practice_partner( void* context, const char*, std::int64_t demo ) {
			static_cast< coop_log_t* >( context )->m_log += "partner:" + std::to_string( demo ) + ";";
			return true;
		}

		bool coop_partner_offered( void* ) {
			return true;
		}

		cm::cm_actions_t coop_board_actions( coop_log_t& log ) {
			cm::cm_actions_t actions{ };
			actions.m_context          = &log;
			actions.m_board_panel      = coop_board_panel;
			actions.m_watch_run        = coop_watch_run;
			actions.m_watch_video      = coop_watch_video;
			actions.m_compare_run      = coop_compare_run;
			actions.m_board_revision   = coop_board_revision;
			actions.m_partner_ready    = coop_partner_ready;
			actions.m_practice_partner = coop_practice_partner;
			actions.m_partner_offered  = coop_partner_offered;

			return actions;
		}

		// a robot the boards don't know yet waits for their answer; one they can't learn starts nothing.
		bool practice_waits_for_the_robot( cm::ChamberPanel& panel, boards::Boards& boards, coop_log_t& log,
		                                   std::int64_t now ) {
			// the robot isn't known yet: nothing starts until the boards answer again, then the practice does.
			log.m_log.clear( );
			log.m_ready        = cm::partner_ready_t::waiting;
			const bool waiting = !panel.practice_partner( 3, 1 ) && panel.practice_waiting( ) == 707 &&
			                     log.m_log == "ready?707;";
			log.m_ready     = cm::partner_ready_t::ready;
			const bool idle = !panel.update( ) && panel.practice_waiting( ) == 707;
			boards.set_board( "sp_a1_intro1", coop_board( 4, true ), board_status_t::ok,
			                  leaderboard::source_t::new_boards, now );
			const bool started = panel.update( ) && panel.practice_waiting( ) == 0 &&
			                     log.m_log == "ready?707;ready?707;partner:707;";

			// a robot the client can't learn starts nothing.
			log.m_log.clear( );
			log.m_ready       = cm::partner_ready_t::failed;
			const bool failed = !panel.practice_partner( 0, 0 ) && panel.practice_waiting( ) == 0 &&
			                    log.m_log == "ready?700;";
			log.m_ready = cm::partner_ready_t::ready;

			return waiting && idle && started && failed;
		}

		// Tab focuses the player's own run; Left and Right walk each player's buttons, then Compare.
		bool keys_walk_the_coop_row( cm::CmScreen& screen, coop_log_t& log ) {
			cm::ChamberPanel& panel = screen.panel( );
			log.m_log.clear( );
			screen.key( ui_key::tab );
			const auto at          = [ & ]( cm::board_button_t button ) { return panel.board_button( ) == button; };
			const bool watch_first = at( cm::board_button_t::watch );
			screen.key( ui_key::right );
			const bool practice = at( cm::board_button_t::practice );
			screen.key( ui_key::right );
			const bool watch_partner = at( cm::board_button_t::watch_partner );
			screen.key( ui_key::right );
			const bool video_partner = at( cm::board_button_t::video_partner );
			screen.key( ui_key::right );
			const bool practice_partner = at( cm::board_button_t::practice_partner );
			screen.key( ui_key::enter );
			const bool pressed = log.m_log == "ready?701;partner:701;";
			screen.key( ui_key::right );
			const bool compare_last = at( cm::board_button_t::compare ) || at( cm::board_button_t::practice_partner );

			return watch_first && practice && watch_partner && video_partner && practice_partner && pressed &&
			       compare_last;
		}

		// the browser's Board tab, rebuilt when the boards answer; its buttons go to the client. a coop row has
		// Watch, Video and Practice per player (waiting on their robot) and one Compare.
		bool test_cm_board_coop_players( ) {
			Ui             ui;
			Events         events;
			TempFolder     folder{ "cm_coop_board" };
			Store          store;
			boards::Boards boards;

			if( !store.open( folder.path( ) ) )
				return false;

			boards::boards_sources_t board_sources{ };
			if( !boards.install( board_sources ) )
				return false;

			boards.set_steam_id( 300010ULL );
			const auto now = static_cast< std::int64_t >( std::time( nullptr ) );
			boards.set_board( "sp_a1_intro1", coop_board( 4, true ), board_status_t::ok,
			                  leaderboard::source_t::new_boards, now );

			coop_log_t       log{ &boards, { }, cm::partner_ready_t::ready };
			cm::cm_actions_t actions = coop_board_actions( log );

			cm::CmScreen            screen;
			cm::CmScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_store   = &store;
			sources.m_events  = &events;
			sources.m_actions = actions;

			if( !screen.install( sources ) || !screen.open( ) )
				return false;

			// the board tab shows the four runs, with both players' demos and videos.
			screen.key( ui_key::b );
			cm::ChamberPanel&            panel = screen.panel( );
			const boards::board_panel_t& rows  = panel.board_panel( );
			const boards::board_row_t&   first = rows.m_rows[ 0 ];
			const bool shown = panel.board_shown( ) && rows.m_count == 4 && first.m_coop && first.m_demos[ 0 ] == 700 &&
			                   first.m_demos[ 1 ] == 701 && !first.m_has_video[ 0 ] && first.m_has_video[ 1 ];

			// each player's buttons pass that player.
			const bool each = panel.watch_run( 1, 1 ) && panel.watch_video( 1, 1 ) && panel.practice_partner( 1, 1 ) &&
			                  panel.practice_partner( 2, 0 ) &&
			                  log.m_log == "watch:1:1;video:1:1;ready?703;partner:703;ready?704;partner:704;";

			const bool waits = practice_waits_for_the_robot( panel, boards, log, now );
			const bool keys  = keys_walk_the_coop_row( screen, log );
			screen.close( );

			if( !( shown && each && waits && keys ) )
				std::printf( "  shown=%d each=%d waits=%d keys=%d log=%s\n", shown, each, waits, keys,
				             log.m_log.c_str( ) );

			return shown && each && waits && keys;
		}

		// what the browser asked of the client on a solo board.
		struct solo_log_t {
			boards::Boards* m_boards;
			std::string     m_log;
			bool            m_offered;
		};

		bool solo_board_entry( void* context, const char* map, cm::board_entry_t& entry ) {
			return static_cast< solo_log_t* >( context )->m_boards->lookup( map, entry );
		}

		void solo_board_panel( void* context, const char* map, boards::board_panel_t& panel ) {
			static_cast< solo_log_t* >( context )->m_boards->panel( map, panel );
		}

		bool solo_watch_run( void* context, const char* map, std::int32_t row, std::int32_t ) {
			static_cast< solo_log_t* >( context )->m_log += std::string( "watch:" ) + map + ":" +
			                                                std::to_string( row ) + ";";

			return true;
		}

		bool solo_watch_video( void* context, const char* map, std::int32_t row, std::int32_t runner ) {
			static_cast< solo_log_t* >( context )->m_log +=
			    std::string( "video:" ) + map + ":" + std::to_string( row ) + ":" + std::to_string( runner ) + ";";

			return true;
		}

		bool solo_compare_run( void* context, const char* map, std::int32_t row ) {
			static_cast< solo_log_t* >( context )->m_log += std::string( "compare:" ) + map + ":" +
			                                                std::to_string( row ) + ";";

			return row >= 0;
		}

		std::uint32_t solo_board_revision( void* context ) {
			return static_cast< solo_log_t* >( context )->m_boards->revision( );
		}

		cm::partner_ready_t ready_partner( void*, const char*, std::int64_t ) {
			return cm::partner_ready_t::ready;
		}

		bool solo_practice_partner( void* context, const char* map, std::int64_t demo ) {
			static_cast< solo_log_t* >( context )->m_log += std::string( "partner:" ) + map + ":" +
			                                                std::to_string( demo ) + ";";

			return true;
		}

		bool solo_partner_offered( void* context ) {
			return static_cast< solo_log_t* >( context )->m_offered;
		}

		cm::cm_actions_t solo_board_actions( solo_log_t& log ) {
			cm::cm_actions_t actions{ };
			actions.m_context        = &log;
			actions.m_board          = solo_board_entry;
			actions.m_board_panel    = solo_board_panel;
			actions.m_watch_run      = solo_watch_run;
			actions.m_watch_video    = solo_watch_video;
			actions.m_compare_run    = solo_compare_run;
			actions.m_board_revision = solo_board_revision;

			// Practice with this partner, while a recorded partner is offered; only a coop run's players have it.
			actions.m_partner_ready    = ready_partner;
			actions.m_practice_partner = solo_practice_partner;
			actions.m_partner_offered  = solo_partner_offered;

			return actions;
		}

		// where the player's own row of the window of the whole board lies.
		std::int32_t window_slot( std::int32_t place ) {
			return row_window_slot( place, static_cast< std::int32_t >( boards::max_window_rows ) );
		}

		// the keyboard moves onto the rows' buttons and presses them.
		bool keys_press_row_buttons( cm::CmScreen& screen, solo_log_t& log ) {
			const auto row_focus = []( std::int32_t place ) {
				return static_cast< std::int32_t >( cm::panel_focus_t::board_row ) + place;
			};

			cm::ChamberPanel& keys = screen.panel( );
			screen.key( ui_key::tab );
			const bool on_row = static_cast< std::int32_t >( keys.focus( ) ) == row_focus( 141 ) &&
			                    keys.board_button( ) == cm::board_button_t::compare;
			screen.key( ui_key::down );
			screen.key( ui_key::right );
			screen.key( ui_key::enter );
			const bool pressed = static_cast< std::int32_t >( keys.focus( ) ) == row_focus( 142 ) &&
			                     keys.board_button( ) == cm::board_button_t::watch &&
			                     log.m_log == "watch:sp_a1_intro1:142;";
			screen.key( ui_key::up );
			screen.key( ui_key::right );
			const bool no_demo = static_cast< std::int32_t >( keys.focus( ) ) == row_focus( 141 ) &&
			                     keys.board_button( ) == cm::board_button_t::compare;

			return on_row && pressed && no_demo;
		}

		// WR, a scroll far down and My PB: the window follows, and a row scrolled away is bound again.
		bool window_follows_the_focus( cm::CmScreen& screen, solo_log_t& log ) {
			cm::ChamberPanel&            keys  = screen.panel( );
			const boards::board_panel_t& panel = keys.board_panel( );
			keys.jump_board( true );
			const bool at_top = panel.m_first == 0 && panel.m_rows[ 0 ].m_entry == 0;
			keys.show_window( 250 );
			const bool scrolled = panel.m_first == 250 && panel.m_rows[ window_slot( 250 ) ].m_entry == 250;
			screen.key( ui_key::enter );
			const bool rebound = panel.m_first <= 141 &&
			                     141 < panel.m_first + static_cast< std::int32_t >( panel.m_count ) &&
			                     log.m_log.find( "compare:sp_a1_intro1:141;" ) != std::string::npos;
			keys.jump_board( false );
			const bool own_place = panel.m_rows[ window_slot( 141 ) ].m_you;

			return at_top && scrolled && rebound && own_place;
		}

		// Shift+Tab from the board and Escape give the keys back.
		bool keys_leave_the_rows( cm::CmScreen& screen ) {
			cm::ChamberPanel& keys = screen.panel( );
			screen.key( ui_key::tab, true );
			const bool left_rows = keys.focus( ) == cm::panel_focus_t::none && screen.showing( );
			screen.key( ui_key::tab );
			screen.key( ui_key::escape );

			return left_rows && keys.focus( ) == cm::panel_focus_t::none && screen.showing( );
		}

		// the tab shows the window of the board around the player, and its buttons go to the client.
		bool board_tab_shows_and_acts( cm::CmScreen& screen, solo_log_t& log ) {
			// the table has the WR; the panel's own tab first.
			const bool table = screen.selected( ) == 0 &&
			                   std::strcmp( screen.rows( )[ 0 ].m_world_record, "20.00" ) == 0 &&
			                   std::strcmp( screen.detail( ).m_rank, "#142" ) == 0 && !screen.panel( ).board_shown( ) &&
			                   screen.panel( ).board_panel( ).m_count == 0;
			screen.key( ui_key::b );
			const boards::board_panel_t& panel = screen.panel( ).board_panel( );

			// the whole board scrolls: it opens with the window around the player's place.
			const bool shown =
			    screen.panel( ).board_shown( ) && panel.m_count == boards::max_window_rows && panel.m_total == 300 &&
			    panel.m_own == 141 &&
			    panel.m_first ==
			        row_window_around( 300, static_cast< std::int32_t >( boards::max_window_rows ), 141 ) &&
			    panel.m_rows[ window_slot( 141 ) ].m_you && std::strcmp( panel.m_rank, "300 runs on the board" ) == 0;

			const bool actions_ran =
			    screen.panel( ).watch_run( 12, 0 ) && screen.panel( ).watch_video( 3, 0 ) &&
			    screen.panel( ).compare_run( 2 ) && !screen.panel( ).compare_run( -1 ) &&
			    !screen.panel( ).practice_partner( 141, 0 ) &&
			    log.m_log ==
			        "watch:sp_a1_intro1:12;video:sp_a1_intro1:3:0;compare:sp_a1_intro1:2;compare:sp_a1_intro1:-1;";

			// the partner turned off: the board built again has no practice button.
			log.m_offered = false;
			log.m_log.clear( );
			screen.key( ui_key::b );
			screen.key( ui_key::b );
			const bool not_offered = !screen.panel( ).practice_partner( 141, 0 ) && log.m_log.empty( );
			log.m_offered          = true;

			return table && shown && actions_ran && not_offered;
		}

		// a newer answer is picked up at the next frame.
		bool board_picks_up_answers( cm::CmScreen& screen, boards::Boards& boards, Events& events ) {
			auto quicker         = long_board( 300 );
			quicker[ 0 ].m_score = 1500;
			boards.set_board( "sp_a1_intro1", quicker, board_status_t::stale, leaderboard::source_t::new_boards,
			                  static_cast< std::int64_t >( std::time( nullptr ) ) - 7200 );
			game_state_t state{ };
			state.m_loading = true;
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );

			return std::strcmp( screen.rows( )[ 0 ].m_world_record, "15.00" ) == 0 &&
			       std::strstr( screen.panel( ).board_panel( ).m_note, "2 h ago" ) != nullptr;
		}

		// the open tab and the chamber shown are remembered across closing the browser.
		bool board_tab_is_remembered( cm::CmScreen& screen, const cm::CmScreen::sources_t& sources ) {
			screen.key( ui_key::b );
			const bool back = !screen.panel( ).board_shown( );

			// the runs and the board take turns.
			const bool history = !screen.panel( ).board_shown( );
			screen.panel( ).show_board( true );
			const bool swapped = screen.panel( ).board_shown( ) && screen.panel( ).board_panel( ).m_count > 0;
			screen.panel( ).show_board( false );
			const bool runs = !screen.panel( ).board_shown( ) && screen.panel( ).board_panel( ).m_count == 0;

			// the open tab is remembered: the browser opens on the board again.
			screen.panel( ).show_board( true );
			screen.remove( );
			const bool remembered = screen.install( sources ) && screen.open( ) && screen.panel( ).board_shown( );

			// and so is the chamber it showed, played or not.
			screen.select_chamber( 2 );
			screen.close( );
			const bool browsed = screen.open( ) && screen.selected( ) == 2;

			return back && history && swapped && runs && remembered && browsed;
		}

		bool test_cm_board_tab( ) {
			Ui             ui;
			Events         events;
			TempFolder     folder{ "cm_board" };
			Store          store;
			boards::Boards boards;

			if( !store.open( folder.path( ) ) )
				return false;

			boards::boards_sources_t board_sources{ };
			if( !boards.install( board_sources ) )
				return false;

			boards.set_steam_id( 1000142ULL );
			boards.set_board( "sp_a1_intro1", long_board( 300 ), board_status_t::ok, leaderboard::source_t::new_boards,
			                  static_cast< std::int64_t >( std::time( nullptr ) ) );

			solo_log_t       log{ &boards, { }, true };
			cm::cm_actions_t actions = solo_board_actions( log );

			Config                  config;
			cm::CmScreen            screen;
			cm::CmScreen::sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_config  = &config;
			sources.m_store   = &store;
			sources.m_events  = &events;
			sources.m_actions = actions;

			if( !screen.install( sources ) || !screen.open( ) )
				return false;

			const bool acted = board_tab_shows_and_acts( screen, log );

			// the keyboard reaches the rows' buttons, from the player's row on.
			log.m_log.clear( );
			const bool rows_pressed  = keys_press_row_buttons( screen, log );
			const bool rows_followed = window_follows_the_focus( screen, log );
			const bool rows_left     = keys_leave_the_rows( screen );

			if( !( rows_pressed && rows_followed && rows_left ) )
				std::printf( "  pressed=%d followed=%d left=%d log=%s\n", rows_pressed, rows_followed, rows_left,
				             log.m_log.c_str( ) );

			log.m_log.clear( );

			const bool rebuilt    = board_picks_up_answers( screen, boards, events );
			const bool remembered = board_tab_is_remembered( screen, sources );

			screen.remove( );
			boards.remove( );
			store.close( );

			return acted && rows_pressed && rows_followed && rows_left && rebuilt && remembered;
		}

		constexpr test_t tests[]{
		    { "boards cm board tab", test_cm_board_tab },
		    { "boards cm board coop players", test_cm_board_coop_players },
		    { "cm browser waits for its times", test_cm_waits },
		};
	}

	test_table_t cm_board_tests( ) noexcept {
		return make_table( tests );
	}
}
