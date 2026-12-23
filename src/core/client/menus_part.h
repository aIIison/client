#pragma once

#include "boards/boards.h"
#include "challenge_mode/cm_finish_screen.h"
#include "challenge_mode/cm_screen.h"
#include "client.h"
#include "console/console.h"
#include "console_takeover.h"
#include "fullgame/fullgame_screen.h"
#include "leaderboard.h"
#include "menus/menu_screen.h"
#include "menus/pause_screen.h"
#include "pause_takeover.h"
#include "practice/practice_screen.h"
#include "run/preflight_screen.h"
#include "settings/session_panel.h"

namespace p2sr {

	// the main menu and the screens it opens, the pause menu, the pre-run
	// check and the console, with the leaderboards they show.
	struct MenusPart {
		explicit MenusPart( Client* client ) : m_client( client ) {
		}

		// the install steps, in the order Client runs them.
		void install_boards( );
		void install_menu( );
		void install_browser( );
		void install_finish( );
		void install_fullgame( );
		void install_practice( );
		void install_pause( );
		void install_console( );
		// the pre-run check, which every run badge opens, after run mode.
		void install_preflight( );
		void add_commands( );

		// what the menus ask of the game: resume it with gameui_hide (the stock
		// Resume), leave the map, quit.
		bool resume_game( );
		bool leave_map( );
		bool quit_game( );

		// the recorded partner is offered in run mode too: starting it switches to practice.
		static bool partner_offered( void* context );
		// every screen's Play (the challenge mode browser's and the Fullgame
		// screen's) starts in Run mode, whatever the mode was, through the mode
		// switch with its coop check and the badge; Practice switches to practice
		// mode, and Continue keeps the mode.
		static void play_in_run_mode( void* context );

		// menus_browser.cpp: what the challenge mode browser's buttons do.
		cm::cm_actions_t browser_actions( ) const;

		bool play_from_browser( const char* map );
		bool practice_from_browser( const char* map );
		void return_to_browser( );
		bool partner_here( ) const;
		bool host_in_lobby( const char* map, bool practice );
		bool practice_in_lobby( const char* map );
		bool open_lobby( const char* map, const char* );
		bool watch_pb( const char* map );
		int  feature_switch( feature_t which, bool& available ) const;

		void                board_panel( const char* map, boards::board_panel_t& panel );
		bool                compare_with_run( const char* map, std::int32_t row );
		cm::partner_ready_t partner_ready( const char* map, std::int64_t demo );
		bool                practice_with_partner( const char* map, std::int64_t demo );

		// menus_browser.cpp: and the run-finished panel's.
		cm::finish_actions_t finish_actions( ) const;

		void timer_finished( const timer_finish_event_t& event );
		bool restart_run( );
		bool next_chamber( const char* map );
		bool watch_finished_demo( const char* title );
		bool pause_game( );

		Client* m_client{ };

		menu::MenuScreen         m_menu;
		cm::CmScreen             m_cm;             // the challenge mode browser the menu opens
		cm::CmFinishScreen       m_cm_finish;      // the run-finished panel
		fullgame::FullgameScreen m_fullgame_menu;  // the Fullgame screen the menu opens
		practice::PracticeScreen m_practice;       // the Practice screen the menu opens

		// the leaderboards row: the leaderboard client and its worker, and what
		// the CM browser and the menu show from it.
		Leaderboard    m_leaderboard;
		boards::Boards m_boards;

		// the pause menu, its Session settings panel, and the takeover of the
		// game's own that opens it.
		pause::PauseScreen     m_pause;
		settings::SessionPanel m_session_panel;
		PauseTakeover          m_pause_takeover;

		// the pre-run check: what keeps an attempt from counting or from showing
		// as verified, with a fix for each.
		preflight::PreflightScreen m_preflight;

		// the client's console, and the takeover of the game's own panel.
		console::Console m_console;
		ConsoleTakeover  m_console_takeover;
	};

	// a callback that calls the menus: menus_callback< &MenusPart::leave_map >.
	template < auto... path >
	inline constexpr auto menus_callback = member_callback< &Client::menus, path... >;

}
