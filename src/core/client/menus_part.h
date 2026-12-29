#pragma once

#include "board_submit/board_submit.h"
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
#include "menus/runner_checklist.h"
#include "pause_takeover.h"
#include "partner_screen/partner_screen.h"
#include "practice/practice_screen.h"
#include "run/preflight_screen.h"
#include "settings/session_panel.h"
#include "workshop/local_maps.h"
#include "workshop/map_download.h"
#include "workshop/steam_details.h"
#include "workshop/steam_lists.h"
#include "workshop/workshop_finish.h"
#include "workshop/workshop_screen.h"

namespace p2sr {

	// the main menu and the screens it opens, the pause menu, the pre-run
	// check and the console, with the leaderboards they show.
	struct MenusPart {
		explicit MenusPart( Client* client ) : m_client( client ) {
		}

		// -- the install steps, in the order Client runs them --

		void install_boards( );
		void install_submitting( );
		void install_menu( );
		void install_browser( );
		void install_finish( );
		void install_workshop_finish( );
		void install_fullgame( );
		void install_practice( );
		void install_partner_screen( );
		void install_workshop_page( );
		void connect_workshop_page( );
		void connect_workshop_maps( );
		void install_workshop_download( );
		void install_pause( );
		void install_console( );
		void install_preflight( );  // after run mode: every run badge opens the check
		void install_checklist( );  // before the imports: its row comes first in their section
		void add_commands( );

		// -- what every menu asks of the game (menus_part.cpp) --

		bool resume_game( );  // gameui_hide, the stock Resume
		bool pause_game( );   // false when the stock pause menu would open over the client's
		bool leave_map( );
		bool quit_game( );
		bool open_settings( );

		// every screen's Play starts in Run mode, whatever the mode was. Practice
		// switches to practice mode, and Continue keeps the mode.
		void play_in_run_mode( );
		bool in_run_mode( ) const;

		// an online coop session, not both players on this screen.
		bool online_coop( ) const;

		// the recorded partner is offered in run mode too: starting it switches to practice.
		bool partner_offered( ) const;

		// a chamber started from the browser comes back to the browser.
		void return_to_browser( );

		// -- the boards (menus_part.cpp) --

		boards::boards_sources_t boards_sources( );

		void ask_steam_id( const frame_event_t& event );
		void take_level_steam_id( const level_start_event_t& event );

		// -- the account on the boards, and submitting runs (menus_submit.cpp) --

		board_submit::BoardSubmit::sources_t submit_sources( );

		bool add_account_row( );
		bool add_submit_row( );

		// where it looks for key files. a scripted test has folders of its own, and opens no browser.
		std::string sar_folder( ) const;
		std::string downloads_folder( ) const;
		bool        open_key_page( const char* url ) const;
		bool        read_clipboard( std::string& text ) const;

		void          submitting_changed( );
		void          press_account( std::int32_t button );
		const char*   account_note( );
		void          toggle_submitting( std::int32_t );
		void          submit_finished( const timer_finish_event_t& event );
		std::uint32_t board_revision( ) const;

		// -- the main menu (menus_part.cpp) --

		bool                 start_menu( );
		void                 read_pictures( const frame_event_t& event );
		menu::menu_actions_t menu_actions( ) const;

		bool open_screen( const char* screen );
		bool open_elsewhere( const char* section );
		bool open_setting( const char* label );

		// the player card, on every screen's model "player" (features/menus/player_card.h).
		void                        install_player_card( );
		menu::player_card_sources_t player_card_sources( ) const;
		std::uint64_t               player_steam_id( ) const;
		bool                        open_profile( );
		bool                        open_browser( );
		bool                        open_fullgame_board( const char* category );
		bool                        board_entry( const char* map, cm::board_entry_t& entry );
		bool                        board_pending( const char* map ) const;

		// -- the runner checklist (menus_checklist.cpp) --

		void wait_for_checklist( );
		void open_first_checklist( const frame_event_t& event );
		void open_checklist_row( std::int32_t action );
		bool open_checklist( );

		menu::checklist_state_t checklist_state( menu::checklist_step_t step );
		menu::checklist_state_t board_times_state( ) const;
		menu::checklist_state_t auto_submit_state( );
		menu::checklist_state_t speedrun_name_state( ) const;

		void        do_checklist_step( menu::checklist_step_t step );
		void        set_up_auto_submit( );
		std::string restart_keys( ) const;

		// -- the challenge mode browser (menus_browser.cpp) --

		cm::cm_actions_t browser_actions( ) const;

		// the main menu's Continue card starts its chamber so too.
		bool play_from_browser( const char* map );

		bool practice_from_browser( const char* map );
		void hold_boards( bool hold );
		bool host_in_lobby( const char* map );
		bool open_lobby( const char* map, const char* );
		bool watch_pb( const char* map );
		int  feature_switch( feature_t which, bool& available ) const;

		void board_panel( const char* map, boards::board_panel_t& panel );
		bool compare_with_run( const char* map, std::int32_t row );

		// -- the Workshop page and the panel at a workshop map's end (menus_workshop.cpp) --

		workshop::page_sources_t workshop_sources( );
		workshop::map_names_t    workshop_names( ) const;

		// a workshop map's picture for the loading screen, from the disk. false for a map without one.
		bool workshop_picture( const char* map, image_t& behind ) const;

		std::int32_t workshop_pb( const workshop::map_t& map ) const;
		std::int64_t workshop_last_played( const std::string& file ) const;
		bool         ask_workshop_list( const workshop::request_t& request );
		void         tick_workshop( float seconds );
		void         stop_workshop( );

		// downloads into the client's own folder.
		std::uint64_t workshop_limit( ) const;
		bool          use_own_workshop_maps( );

		// false for the map the game is in, and for the game's own ones.
		bool delete_workshop_map( std::uint64_t number );
		bool open_workshop_folder( std::uint64_t number ) const;

		bool play_workshop_map( const char* map );
		bool start_workshop_map( const char* map, const char* );

		// from the pause menu, in the session that runs.
		bool        change_workshop_map( const char* map );
		const char* change_problem( const char* map ) const;

		bool restart_workshop_map( );
		bool leave_workshop_map( );

		// the map that runs was started from the page.
		bool from_workshop_page( ) const;

		// whether the map is on this PC, by its name as the game starts it.
		bool workshop_map_here( const char* map ) const;

		// one of the game's coop maps, or a workshop map known to be for two players.
		bool coop_map( const char* map ) const;

		void next_workshop_map( workshop::next_map_t& next ) const;
		bool online_host( ) const;
		void ask_partner_for_next( const workshop::map_t& map, workshop::next_map_t& next ) const;
		bool play_next_workshop_map( );
		bool start_next_workshop_map( const char* map, const char* );

		// -- the run-finished panel (menus_browser.cpp) --

		cm::finish_actions_t finish_actions( ) const;

		// how it pauses the game under it, as a workshop map's panel does.
		void pause_behind( pause_actions_t& actions ) const;

		void timer_finished( const timer_finish_event_t& event );
		bool restart_run( );
		bool next_chamber( const char* map );
		bool watch_finished_demo( const char* title );

		// -- the Fullgame screen (menus_fullgame.cpp) --

		fullgame::fullgame_actions_t fullgame_actions( ) const;

		bool play_fullgame( const char* map, bool practice );
		bool play_run_save( const char* save, bool practice );
		bool play_coop_fullgame( const char* map, const char* category, bool practice );
		bool play_solo_coop( const char* map, bool practice );
		bool continue_fullgame( const char* save );

		// what the pre-run check lets go.
		bool start_run( const char* map, const char* );
		bool start_run_save( const char* save, const char* );
		bool start_coop_run( const char* map, const char* category );
		bool start_solo_coop_run( const char* map, const char* );
		bool load_save( const char* save, const char* );

		// passes on whether a new run's start worked; the run that was going ends then.
		bool end_run_after( bool started );

		// -- the Practice screen (menus_fullgame.cpp) --

		practice::practice_actions_t practice_actions( ) const;

		bool          start_practice( const char* map, bool challenge );
		bool          practice_triggers( const char* map, bool challenge );
		bool          practice_with_recorded_partner( const char* map );
		void          partner_run( const char* map, practice::partner_run_t& run );
		std::uint32_t partner_revision( ) const;

		// its Takeover block.
		practice::takeover_actions_t practice_takeover_actions( ) const;
		bool                         takeover_offered( ) const;
		void                         takeover_run( const char* map, bool partner, practice::takeover_run_t& run );

		// -- the pause menu (menus_pause.cpp) --

		bool                          start_pause( );
		pause::PauseScreen::sources_t pause_sources( );
		pause::pause_actions_t        pause_actions( ) const;

		bool restart_from_pause( );
		bool run_going( ) const;
		bool load_chamber( const char* map );
		bool load_picked_chamber( const char* map, const char* );
		bool go_to_hub( );

		// where Select chamber picks the session's next map: that screen's name, null for the menu's own list, and
		// opening it.
		pause::picker_t picker_screen( ) const;
		const char*     picker( ) const;
		bool            open_picker( );

		bool start_session_panel( );
		void read_session_where( settings::session_where_t& where ) const;
		bool switch_to_practice( );  // at once, without asking; always true

		bool start_pause_takeover( );
		bool open_pause( );
		bool keep_pause_closed( ) const;

		// what holds the game paused, in words; null when it is nothing the client knows of.
		const char* pause_cause( ) const;

		bool panel_holds_pause( ) const;  // a finished attempt's panel, or the pre-run check

		// -- the pre-run check (menus_preflight.cpp) --

		using checked_run_t = decltype( preflight::start_t::m_run );

		// every start goes through the check, which may hold it first. run gets target and extra.
		bool start_checked( checked_run_t run, const char* target, const char* extra = nullptr );

		preflight::preflight_actions_t preflight_actions( ) const;

		void read_setup( preflight::setup_t& setup );
		void read_mods( preflight::setup_t& setup ) const;
		void read_modpacks( preflight::setup_t& setup ) const;
		bool apply_fix( preflight::fix_t fix, feature_t feature );
		bool switch_mods_off( );
		bool switch_modpacks_off( );
		bool set_game_variable( const char* name, float value );
		bool over_pause( ) const;
		bool paused_below( ) const;  // by the pause menu or a workshop map's panel, which a cancelled start goes back to

		// -- the console (menus_console.cpp) --

		bool                       start_console( );
		console::console_sources_t console_sources( ) const;

		void run_typed_line( const char* line );
		bool pause_for_console( );
		void resume_from_console( );
		bool console_key_to_game( ) const;

		// whether a screen has the keys: one of the client's, or the game's own menu.
		bool screen_up( ) const noexcept;

		bool start_console_takeover( );
		bool open_console( );
		void console_takeover_failed( const char* why );

		Client* m_client{ };

		GamePictures                  m_pictures;  // behind the menus
		menu::MenuScreen              m_menu;
		menu::PlayerCard              m_player_card;      // beside Continue, and in the other screens' top bars
		menu::RunnerChecklist         m_checklist;        // over the main menu at the first start
		bool                          m_hud_seen{ };      // its HUD line opened the layout editor
		cm::CmScreen                  m_cm;               // the challenge mode browser the menu opens
		cm::CmFinishScreen            m_cm_finish;        // the run-finished panel
		workshop::FinishScreen        m_workshop_finish;  // and a workshop map's
		fullgame::FullgameScreen      m_fullgame_menu;    // the Fullgame screen the menu opens
		practice::PracticeScreen      m_practice;         // the Practice screen the menu opens
		partner_screen::PartnerScreen m_partner_screen;   // a full coop run with a recorded partner, from the Fullgame screen
		workshop::LocalMaps           m_workshop_here;    // the workshop maps on this PC
		workshop::MapDownload         m_workshop_download;
		setting_id_t                  m_workshop_limit{ invalid_setting };
		workshop::SteamLists          m_workshop_lists;    // what the Workshop page asks of Steam
		workshop::SteamDetails        m_workshop_details;  // and about the marked map
		workshop::WorkshopScreen      m_workshop_page;     // the Workshop page the menu opens

		// the leaderboards row: the leaderboard client and its worker, and what
		// the CM browser and the menu show from it.
		Leaderboard               m_leaderboard;
		boards::Boards            m_boards;
		board_submit::BoardSubmit m_board_submit;
		const char*               m_account_button{ "" };  // the account row's second one, also while it fades away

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

	// and one that asks the boards: boards_callback< &boards::Boards::revision >.
	template < auto function >
	inline constexpr auto boards_callback = menus_callback< &MenusPart::m_boards, function >;

}
