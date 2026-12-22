#pragma once

#include "attempts/attempts.h"
#include "cm/cm_finish_screen.h"
#include "cm/cm_screen.h"
#include "config.h"
#include "chat/chat.h"
#include "chat_takeover.h"
#include "console/console.h"
#include "console_takeover.h"
#include "demos/demo_commands.h"
#include "demos/demo_stamps.h"
#include "demos/demos.h"
#include "demos/demo_start.h"
#include "demos/demo_values.h"
#include "demos/engine_demo_player.h"
#include "demos/engine_demo_recorder.h"
#include "demos/watched_run.h"
#include "demos_screen/demos_screen.h"
#include "engine_bridge.h"
#include "events.h"
#include "feature_table.h"
#include "fixes.h"
#include "fullgame/fullgame.h"
#include "fullgame_screen/fullgame_screen.h"
#include "fullgame/fullgame_hud.h"
#include "game_restart/resume.h"
#include "game_state.h"
#include "hide_cm_popup.h"
#include "hide_stock_menu.h"
#include "map_from_challenge.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "latency_rows.h"
#include "leaderboard_guard.h"
#include "load_hooks.h"
#include "loading/boot_screen.h"
#include "loading/startup_files.h"
#include "loading/loading_screen.h"
#include "menu/menu_screen.h"
#include "menu_cursor.h"
#include "mod_loader.h"
#include "mods_screen.h"
#include "mouse_message_count.h"
#include "plugin_block.h"
#include "startup_picture.h"
#include "startup_stages.h"
#include "practice_screen/practice_screen.h"
#include "preflight/preflight_screen.h"
#include "sar_import/sar_import_screen.h"
#include "livesplit_import/livesplit_import.h"
#include "render_hook.h"
#include "run_mode/run_mode.h"
#include "screen_lines.h"
#include "settings/feature_settings.h"
#include "settings/about_page.h"
#include "settings/menu_sounds.h"
#include "settings/session_panel.h"
#include "settings/settings_screen.h"
#include "store.h"
#include "practice/practice.h"
#include "recorded_partner/recorded_partner.h"
#include "recorded_partner/test_drive.h"
#include "restart/restart.h"
#include "crosshair/crosshair.h"
#include "custom_actions/custom_actions.h"
#include "custom_actions/custom_actions_page.h"
#include "ghost/ghost.h"
#include "timer/timer.h"
#include "triggers/triggers.h"
#include "update_check/update_check.h"
#include "ui.h"
#include "game_options/game_options_screen.h"
#include "game_options/cvar_rows.h"
#include "game_options/held_keys.h"
#include "game_options/remembered_cvar.h"
#include "leaderboard.h"
#include "boards/boards.h"
#include "boards/demo_watch.h"
#include "boards/playback.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers_page.h"
#include "pause/pause_screen.h"
#include "pause_takeover.h"
#include "coop_lobby/coop_lobby_screen.h"
#include "match_lobby.h"
#include "coop/coop_link.h"
#include "coop/host_swap.h"
#include "coop/remote_view.h"
#include "coop/robot_switch.h"
#include "modpacks/modpacks.h"
#include "modpacks/modpacks_page.h"
#include "viewsnaps/viewsnap_hud.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_base.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"

#include <memory>
#include <string>
#include <vector>

namespace p2sr {

	// how the boot step started the client.
	struct startup_t {
		const char* m_user_data;  // the user data folder; never inside the game install
		bool        m_safe_mode;  // -p2sr_safe: start with every mod disabled
		bool        m_test_mode;  // -p2sr_test: a scripted check; nothing goes to the boards
	};

	// the client: owns every feature as a member, installs them at startup,
	// routes engine events to them, and serves p2sr_status. a feature that
	// fails to install stays off and is listed; it never stops the others.
	// the core library has exactly one, g_client; tests make their own.
	class Client {
	public:
		~Client( );
		Client( )                          = default;
		Client( const Client& )            = delete;
		Client& operator=( const Client& ) = delete;

		// install every feature. false only when the client can't run at all
		// (no user data folder); partial failures are collected instead.
		bool startup( const startup_t& startup );

		// remove every feature in an explicit order; safe to call twice.
		void shutdown( );

		bool started( ) const noexcept {
			return m_started;
		}

		Events& events( ) noexcept {
			return m_events;
		}

		Config& config( ) noexcept {
			return m_config;
		}

		Store& store( ) noexcept {
			return m_store;
		}

		Ui& ui( ) noexcept {
			return m_ui;
		}

		// a console command line through the engine bridge, as if typed into
		// the console (EngineBridge::run_command). game thread only; false
		// before the engine is up.
		bool run_command( const char* command ) {
			return m_engine.run_command( command );
		}

		// the snapshot the engine bridge refreshes every tick.
		// client.cpp: a row's value by place as a demo records it (#1339):
		// its value now, the place holding (null: none) and what made it.
		static demos::stamp::place_t place_stamp( const Config& config, const settings::FeatureSettings& rows, setting_id_t setting, const settings::exception_t* place,
		                                          const std::string& trigger );

		const game_state_t& game_state( ) const noexcept {
			return m_game_state;
		}

		// a Solo Co-op run is going on: a splitscreen coop map out of
		// challenge mode, with a Solo Co-op category chosen (#401).
		bool solo_coop_run( ) const noexcept {
			return m_game_state.m_map[ 0 ] && !m_game_state.m_challenge_mode && cm::coop_map( m_game_state.m_map ) &&
			       m_engine.coop_partner( ) == coop_partner_t::splitscreen && m_fullgame.category( ).m_session == fullgame::session_t::splitscreen;
		}

		run_mode_t mode( ) const noexcept {
			return m_mode;
		}

		// switch run and practice mode, reapply every feature, and fire
		// mode_changed. a coop guest whose P2SR host leads the mode (#844)
		// can't: a toast says the host picks it.
		void set_mode( run_mode_t mode );

		// a feature's value, as set by p2sr_feature or the settings screen.
		int feature( feature_t which ) const noexcept;

		// false for a value out of the row's range, or a non-zero value for a
		// feature that failed to install.
		bool set_feature( feature_t which, int value );

		// the feature's install succeeded.
		bool feature_available( feature_t which ) const noexcept;

		// switched on, installed and allowed in the current mode.
		bool feature_active( feature_t which ) const noexcept;

		// the strictest status among active features: the run-mode badge.
		run_status_t run_status( ) const noexcept;

		// every install failure, in install order.
		const std::vector< std::string >& errors( ) const noexcept {
			return m_errors;
		}

		// p2sr_status: one call per line, without the trailing newline. the
		// console prints them; tests read them.
		using print_fn_t = void ( * )( void* context, const char* line );
		void print_status( print_fn_t print, void* context ) const;

		// p2sr_feature [name] [value]: without a name every row; with one,
		// that row and what it does; with a value, the row is set first.
		// arguments counts the command itself, as the console's does. lines
		// go out like print_status's.
		void feature_command( int arguments, const char* name, const char* value, print_fn_t print, void* context );

		// a restart's resume file (#1019), which the core reads before
		// startup: once the menu is up the client goes back where the player
		// was. call it before startup.
		void resume_after_restart( const game_restart::resume_t& resume ) {
			m_resume  = resume;
			m_resumed = true;
		}

		// whether this start has instant savestates: the resume file's, else
		// the boot step's answer (#1218). call it before startup.
		void start_instant( bool instant ) noexcept {
			m_instant_start = instant;
		}

	private:
		// client.cpp: the install order, feature rows and shutdown order.
		void install_features( );
		void require( bool installed, const char* error );
		void require( feature_t which, bool installed, const char* error );
		void apply_enabled_state( ) noexcept;
		// the player funnel follows its row, the mode and the map (#1212).
		void follow_funnel( );

		// client.cpp: Console > Show client details (#1036) follows its row.
		static void follow_console_details( void* client, setting_id_t setting );

		// client.cpp: a kept option's value by place (#1269) goes to its cvar
		// as it starts or stops standing in for the player's, which comes back,
		// once a load is over (placed_options_frame, listening only until then).
		static void follow_placed_option( void* client, setting_id_t setting );
		static void placed_options_frame( void* client, const frame_event_t& event );

		// client.cpp: the switch itself; the host's mode line (#844) comes
		// in through follow_host_mode.
		void        apply_mode( run_mode_t mode );
		static void follow_host_mode( void* client, run_mode_t mode );

		// client.cpp: a UI feature installs only when the UI can draw and its
		// document is next to the core; otherwise its row says why it's off.
		void require_ui( feature_t which, const char* document, bool ( *install )( Client& client ) );

		// client.cpp: a feature found out on the game thread that it can't
		// work: its row goes off and p2sr_status says why. row_failed< x > is
		// the same as a failure callback of the void* context shape.
		void feature_failed( feature_t which, const char* why );
		template < feature_t which >
		static void row_failed( void* client, const char* why ) {
			static_cast< Client* >( client )->feature_failed( which, why );
		}

		// client.cpp: the folder the core library is in: ui/ (the documents
		// and the theme), triggers/base/ and the first-party mods sit there.
		static std::string core_folder( );

		// client_engine.cpp: the game's folder, which holds bin (the maps
		// are under it); "" before the engine is loaded.
		static std::string game_root( );

		// the approved run saves (#393, #398) the packages and install.ps1
		// bundle in the client folder (scripts/lib/run_saves.ps1); only read.
		static std::string run_saves_folder( ) {
			return core_folder( ) + "/saves";
		}

		// client_run.cpp: the viewsnap base routes read this start
		// (viewsnaps::base_to_read), chosen once so the feature and its page agree.
		const std::string& viewsnap_base( );

		// client.cpp: the mods, started last so they see every client setting
		// and HUD element.
		void install_mods( );

		// client.cpp: the performance fixes installed on the game thread, and
		// p2sr_performance's switch of their rows.
		void fixes_installed( );
		void set_performance( const feature_values_t& values );

		// client_engine.cpp: the render hook, the engine bridge, the
		// performance fixes, automatic demos and the front-end trims: the
		// loading screen, the load hooks, the popups and the menu cursor.
		void install_engine( );

		// client_engine.cpp: the newer DXVK from the client folder (#383),
		// before the engine loads the game's own.
		void install_bundled_dxvk( );
		// client_engine.cpp: the client's Vulkan layer (#1177, #1176), in the
		// loader's environment before the renderer starts, and a window's
		// vsync through it (#1175), from mat_vsync every frame.
		void        install_vulkan_layer( );
		static void follow_window_vsync( void* client, const frame_event_t& event );
		// and the Video page's NVIDIA Reflex and AMD Anti-Lag 2 rows (#1180),
		// which show once the game's device says which path it has.
		void        install_latency_rows( );
		void        choose_latency_path( ) noexcept;
		static void follow_latency_rows( void* client, setting_id_t setting );
		static void offer_latency_rows( void* client, const frame_event_t& event );
		void        install_instant_savestates( );

		// client_restart.cpp: the one-click restarts (#1019). instant
		// savestates are no setting (#1218): the badge offers a restart that
		// changes them for one game, which writes the resume file, starts
		// p2sr.exe again and quits. the next start goes back where the player
		// was (resume_frame), and p2sr_status says which of their hooks this
		// start has. savestates exist only in a start with them;
		// savestates_need says what one without them needs, for the
		// savestate row and keys (null in a start with them).
		bool               can_restart( ) const;
		const char*        savestates_need( ) const;
		void               offer_restart( );
		bool               restart_game( bool instant );
		static const char* switching_caption( bool instant ) noexcept;
		bool               launch_restart( bool instant, const std::string& picture );
		static void        switch_frame( void* client, const frame_event_t& event );
		static void        resume_frame( void* client, const frame_event_t& event );
		static void        resume_place( void* client, const level_start_event_t& event );
		static void        resume_place_frame( void* client, const frame_event_t& event );
		void               resume( );
		bool               open_resumed_screen( );
		void               print_instant_status( print_fn_t print, void* context ) const;

		// client_engine.cpp: the first frame, with the engine up: the engine
		// bridge's save redirect for the run saves (#393) goes in.
		void install_save_redirect( );

		// client_engine.cpp: p2sr_trace 0|1, served by the engine bridge: 1
		// records frame times, 0 writes them to <user data>/logs/frame_metrics.csv.
		void trace( bool enabled );

		// client_engine.cpp: the loading screen closed after a load: one line
		// on how it presented during it (#312), for the game tests.
		void log_load( );
		void log_frames( const char* what );
		void log_bar( const char* what, const loading::ProgressBar& bar, std::int64_t gap_us );

		// client_engine.cpp: a game cvar's value; false when it isn't found.
		bool variable_value( const char* name, float& value ) const;
		// a cvar's text as the engine keeps it; false for none.
		bool variable_text( const char* name, std::string& text ) const;

		// client_commands.cpp: the first frame, when the engine bridge has
		// reached the console: the client's own commands go into its registry.
		static void connect_console( void* client, const frame_event_t& event );

		// client_engine.cpp: the display adjustments (#497): their console
		// part on the first frame, their device hooks once the render hook
		// draws; out at the game's client shutdown, while its modules are loaded.
		static void attach_display( void* client, const frame_event_t& event );
		static void attach_input( void* client, const frame_event_t& event );
		static void startup_stage( void* client, const char* stage );
		static void remove_display( void* client, const client_shutdown_event_t& event );

		// client_run.cpp: the challenge mode run (timer, guard,
		// restart, practice tools, triggers, ghost, coop link) and the
		// fullgame timer; the boards; run mode; the trigger editor.
		void install_run( );
		void install_boards( );
		void install_run_mode( );
		void install_trigger_tools( );
		void install_crosshair( );
		// the stock crosshair as the custom one leaves it (#774): its dots and
		// brackets hidden under the custom ones, its size row in 1080p pixels
		// with Scale with resolution (#1484).
		void update_stock_crosshair( );

		// client_run.cpp: a map finished loading: its trigger set is read.
		void map_loaded( const char* map );

		// client_run.cpp: a level started: the map start_map loaded gets its
		// challenge mode switch.
		void level_started( const char* map );
		// client_run.cpp: a level started that this game runs the server for,
		// coop (#849) or single player challenge mode (#1643), in run mode
		// with sv_cheats off: the match session's cheat mark goes.
		void clear_session_cheats( const char* map );
		// client_run.cpp: this player's coop progress in the game's own
		// keeping, for the reset's wait (#1376).
		static coop_lobby::coop_progress_t coop_progress( void* context );
		// client_run.cpp: keeps the live values of the options the game
		// doesn't (game_options::kept_options) in the client's config, and
		// sets them again once the fixes installed (#249, #424), and the ones
		// the client owns at every level start too (#549).
		void remember_options( );
		void restore_options( bool owned_only );
		// a Video page row set variable: kept at once, not only at the next
		// level start (load_uncap's 0 can still hold fps_max then).
		void option_changed( const char* variable, float value );
		bool keeps( const game_options::kept_option_t& option ) const;

		// client_run.cpp: start an official map, in challenge mode or not: the
		// menu's Continue, the CM browser, a fullgame New game and chapter,
		// and the Practice screen. false for a map that isn't official (or
		// without challenge mode, for challenge), or before the engine is up.
		bool start_map( const char* map, bool challenge );
		// a chamber in challenge mode: the menu's Continue, the CM browser's
		// Play. in Run mode the pre-run check may hold it first (#934).
		bool play_chamber( const char* map );
		// the Restart key, the pause menu's and the run-finished panel's: a
		// new attempt or run, which the pre-run check may hold first (#934).
		// resume: the pause menu's, which lets the game run first.
		bool request_restart( bool resume = false );
		// Solo Co-op: a coop map in a splitscreen game of its own (#401), out
		// of any challenge mode session first. the Fullgame screen's Solo
		// Co-op, and the Practice screen's coop maps without a partner (#770).
		bool start_solo_coop( const char* map, bool challenge = false );
		// starts a coop map in Practice with a recorded partner (#797).
		bool start_partner( const char* map );
		// the Session settings rows of the tools that act when used (#1102).
		bool add_tool_rows( );
		// Run mode: Switch to Practice on each Settings section with
		// practice-only rows; Practice takes them away (#1102).
		void practice_headings( );

		// client_run.cpp: what decides whether the game may upload a finish
		// (#326): the timer's attempt and its legality, and test mode.
		cm::upload_check_t upload_check( ) const noexcept;

		// client_run.cpp: a challenge mode attempt finished: the run-finished
		// panel opens with it, unless the stock scoreboard shows (#326).
		void finish_opened( );

		// client_menu.cpp: the main menu and the screens it opens: the CM
		// browser and its run-finished panel, Fullgame, Practice and Demos.
		void install_menus( );

		// client_menu.cpp: play a demo file (an absolute path) with the
		// playback controls showing title: the Demos screen, the CM browser's
		// PB demo and board runs.
		bool play_demo( const char* path, const char* title );
		bool switch_demo( const char* path, const char* title );
		bool local_pb( const char* map, demo_t& pb ) const;
		bool play_local_pb( const char* map );

		// client_screens.cpp: the HUD, Settings and the HUD layout editor;
		// the game options and Mods pages; the pause menu, the coop lobby and
		// the console.
		void install_hud( );
		void install_menu_sounds( );
		void install_settings_pages( );
		void install_pause( );
		void install_coop_lobby( );
		// the pre-run check (#611), which every run badge opens, after run mode.
		void install_preflight( );
		void install_console( );

		// client_import.cpp: the SAR setup import (#1243): its review, the
		// Import section's rows, the kept binds and p2sr_import_sar.
		void                        install_imports( );      // Settings > General > Import: the SAR setup and LiveSplit imports
		void                        refresh_import( );       // m_import from the snapshot: at start, after Apply and Undo
		void                        keep_imported_binds( );  // the import's binds over a cfg's that bound them again
		static std::string          cfg_folder( );
		sar_import::plan_t          import_plan( const std::string& folder, const std::vector< sar_import::cfg_file_t >& files );
		sar_import::apply_targets_t import_targets( );
		bool                        undo_import( );
		void                        import_command( const char* action, const char* folder );

		void install_chat( );

		// the coop host swap (#431): the pause menu's entry, over the coop
		// link and the match lobby; installed with the coop lobby.
		void        install_host_swap( );
		static void host_swap_frame( void* client, const frame_event_t& event );

		// a key that runs several commands lets go of all of them (#710); in
		// a Run mode demo each press and release that ran Action commands is
		// recorded with them (#1342, stamp_key).
		static void held_keys_frame( void* client, const frame_event_t& event );
		void        stamp_key( std::int32_t code, bool pressed );
		static void preload_frame( void* client, const frame_event_t& event );
		// the settings files are the Client's to save (docs/settings-format-plan.md):
		// once a second when something changed, at a map load and at shutdown.
		static void save_settings_frame( void* client, const frame_event_t& event );

		// Settings > About, after every other page, and the update check that
		// fills its line (#385).
		void install_about_page( );
		void install_preload( );

		// client_screens.cpp: what the menus ask of the game: resume it with
		// gameui_hide (the stock Resume), leave the map, quit.
		bool resume_game( );
		bool leave_map( );
		bool quit_game( );

		// a run's timer goes: a challenge mode attempt or a fullgame run, in
		// either mode.
		bool timer_running( ) const noexcept;
		// the Crosshair section's lock (#1012, #1375): locked while a map is
		// loaded, and for a whole Run mode attempt, whose rows keep the place
		// they had (crosshair_attempt) across its maps until it ends. Called
		// at the map events (in_map, map_change: a map loaded or a level
		// ended), the timer's reset and finish and mode changes (the state's).
		bool crosshair_attempt( ) const noexcept;
		void follow_crosshair_lock( bool in_map, bool map_change );
		void follow_crosshair_lock( );

		// client_screens.cpp: the HUD layout editor, from Settings, the pause
		// menu or p2sr_hud_edit. the screens that would cover the HUD close
		// while it is open and come back when it closes.
		bool open_hud_editor( );

		// client_run.cpp: the trigger editor on the map loaded now, from the
		// Triggers page's Edit and the pause and Practice screens' buttons
		// (#874, #877): the menus close and the game resumes, so the player
		// can walk to where a zone goes. false when the editor refused (Run
		// mode, no map, switched off; a toast says why), and the menus stay.
		bool open_trigger_editor( );
		// the viewsnap route editor panel, over the running game, in Run mode as in Practice.
		bool open_viewsnap_editor( );

		std::string  m_user_data;
		bool         m_safe_mode{ };
		bool         m_test_mode{ };
		bool         m_crosshair_lock{ true };  // the Crosshair section locks while a map is loaded (#1012) and for a Run mode attempt (#1375); off only for game tests
		bool         m_old_keys_moved{ };       // the old key settings became game binds this session (#424)
		Events       m_events;
		Config       m_config;
		setting_id_t m_console_details{ invalid_setting };  // Console > Show client details (#1036)
		// Video > NVIDIA Reflex and AMD Anti-Lag 2 (#1180). their lists are
		// read live by the settings screen.
		LatencyRows      m_latency_rows;
		bool             m_latency_offered{ };
		std::uint32_t    m_latency_frames{ };
		const con_var_t* m_mat_vsync{ };  // follow_window_vsync's, once the engine has it
		Store            m_store;
		Ui               m_ui;
		RenderHook       m_render;
		// mat_monitorgamma, mat_viewportscale and r_intensity under Vulkan
		// (#497); its passes run from the render hook's Present.
		DisplayAdjustments m_display;
		EngineBridge       m_engine;
		// world drawing's lines, engine to UI (#91); three frames of lines
		// are too big for a Client on a test's stack.
		std::unique_ptr< ScreenLines > m_screen_lines;
		Fixes                          m_fixes;
		// the frame trace: 64k samples are a few megabytes, too big for a
		// Client on a test's stack, so they live on the heap from startup on.
		std::unique_ptr< FrameMetrics > m_frame_metrics;
		MouseMessageCount               m_mouse_messages;  // counts into the frame trace while it runs (#1161)
		demos::EngineDemoRecorder       m_demo_recorder;
		demos::DemoStamps               m_demo_stamps;  // verification data in every demo the client records (#583)
		demos::Demos                    m_demos;
		HideStockMenu                   m_hide_stock_menu;
		MenuCursor                      m_menu_cursor;
		// the engine's load start, progress and finish (#172), and the
		// client's loading screen that covers every load with them.
		LoadHooks                  m_load_hooks;
		loading::LoadingScreen     m_loading;
		loading::BootScreen        m_boot;
		loading::SwitchingScreen   m_switching;  // a restart's last frames (#1226)
		game_state_t               m_game_state{ };
		feature_values_t           m_features{ default_features( ) };
		feature_flags_t            m_available{ };
		run_mode_t                 m_mode{ run_mode_t::run };
		bool                       m_started{ };
		std::vector< std::string > m_errors;

		// the challenge mode run (timer, split triggers, HUD), the main menu
		// and the settings screen it opens.
		std::string       m_ui_folder;
		std::string       m_saves_folder;  // the game's save folder, which the Fullgame screen reads
		timer::Timer      m_timer;
		demos::WatchedRun m_watched_run;  // a challenge mode demo the client plays shows its run on the timer
		// single-player demos the client plays start aligned to their tick
		// pairs (#545); the watched run and the playback controls wait for it.
		demos::EngineStartFix    m_demo_start_engine;
		demos::DemoStart         m_demo_start;
		demos::DemoValues        m_demo_values;
		demos::CommandBlock      m_demo_commands;  // what a playing demo's commands may change (#548)
		restart::Restart         m_restart;        // p2sr_restart and auto-restart
		triggers::Matcher        m_triggers;
		triggers::BaseInstaller  m_base_triggers;   // the shipped sets into user data
		viewsnaps::BaseInstaller m_base_viewsnaps;  // the shipped viewsnap routes into user data
		std::string              m_viewsnap_base;   // viewsnap_base( ), once chosen
		ghost::Ghost             m_ghost;           // the ghost of the compared run; reads the timer
		hud::Hud                 m_hud;
		settings::SessionRows    m_session_rows{ m_config };  // the Session settings panel's values (#1079)
		settings::SettingsScreen m_settings{ m_config, m_ui };
		settings::SessionPanel   m_session_panel;
		settings::MenuSounds     m_menu_sounds;
		// the switchable feature rows as settings rows (#263), saved with the config.
		settings::FeatureSettings m_feature_settings;
		menu::MenuScreen          m_menu;
		cm::CmScreen              m_cm;                  // the challenge mode browser the menu opens
		cm::CmFinishScreen        m_cm_finish;           // the run-finished panel (#326)
		fullgame::FullgameScreen  m_fullgame_menu;       // the Fullgame screen the menu opens
		practice::PracticeScreen  m_practice;            // the Practice screen the menu opens
		practice::Practice        m_practice_tools;      // bookmarks, savestates, noclip, timescale, segment loops (3.6)
		std::string               m_instant_problem;     // why instant savestates (#619) are off in this run; empty while they're on
		bool                      m_instant_start{ };    // this start was asked for them: a restart's or the boot step's (#1218)
		bool                      m_instant_session{ };  // this start installed their hooks: never legal (#1019)
		game_restart::resume_t    m_resume;              // the restart this start came from (#1019)
		bool                      m_resumed{ };          // m_resume holds one, not yet gone back to
		std::uint32_t             m_resume_frames{ };    // frames the main menu has been up, before going back
		// a restart on its way out (#1226): the switching screen fades in,
		// its frame is saved for the cover, the boot step starts, and this
		// game quits once the cover shows.
		enum class switch_step_t : std::uint8_t {
			none,
			fading,
			saving,
			covering
		};
		switch_step_t          m_switch_step{ switch_step_t::none };
		bool                   m_switch_instant{ };
		std::uint32_t          m_switch_process{ };              // the boot step started again
		float                  m_switch_seconds{ };              // in this step
		std::string            m_switch_picture;                 // the switching screen's frame, for the cover
		bool                   m_cover_gone{ };                  // this start's first frame closed any cover the boot screen didn't take
		std::string            m_restart_script;                 // p2sr_test_restart's script for the next start (test mode)
		demos::DemosScreen     m_demos_screen;                   // the Demos screen the menu opens
		attempts::SessionStats m_attempts;                       // this session's attempts, for the HUD and the CM browser
		char                   m_start_map[ max_store_map ]{ };  // start_map's map, until its level starts
		bool                   m_start_challenge{ };             // and whether it is in challenge mode
		// Practice's Edit triggers: that editor opens once this map starts (#877).
		char m_edit_triggers_map[ max_store_map ]{ };

		// mods from <user data>/mods and their page in Settings.
		mods::ModLoader  m_mods;
		mods::ModsScreen m_mods_screen;

		// the game's own options (video, audio, controls) as Settings pages;
		// values, binds and the video mode come from the engine bridge.
		game_options::GameOptionsScreen m_game_options;
		// cl_fov, cl_viewmodelfov, fps_max, Render scale and Intensity across
		// game restarts (#249, #424, #497), in game_options::kept_options' order.
		std::array< game_options::RememberedCvar, game_options::kept_option_count > m_remembered;
		// which of them a value by place holds now (#1269), and which still
		// go to the game: a few frames after a load, once load_uncap gave the
		// FPS cap back (its command runs after any queued before it).
		std::array< bool, game_options::kept_option_count > m_placed_options{ };
		std::array< bool, game_options::kept_option_count > m_placed_pending{ };
		static constexpr std::uint32_t                      placed_settle_frames{ 4 };
		std::uint32_t                                       m_placed_frames{ };
		static constexpr std::uint32_t                      placed_wait_frames{ 600 };
		std::uint32_t                                       m_placed_waited{ };
		static constexpr float                              save_interval{ 1.0f };  // seconds
		float                                               m_save_wait{ };
		// slow walk, fullbright and the funnel: the game's cvars the rows set while they differ
		// from the default, and give back (#1059).
		game_options::CvarRows m_cvar_rows;

		// the player's own actions (#1061), bound on Controls, and their page
		// in Settings; each step goes through Settings' and the game options'
		// own models.
		custom_actions::CustomActions     m_custom_actions;
		custom_actions::CustomActionsPage m_custom_actions_page;

		// run and practice mode: the run badge, p2sr_mode and the game's
		// settings the badge reads.
		run_mode::RunMode m_run_mode;

		// the fullgame run (the autosplitter and load_removal rows) and its HUD element.
		fullgame::Timer       m_fullgame;
		fullgame::FullgameHud m_fullgame_hud;

		// viewsnaps (docs/viewsnaps-plan.md) and their HUD hint.
		viewsnaps::Viewsnaps      m_viewsnaps;
		viewsnaps::ViewsnapHud    m_viewsnap_hud;
		viewsnaps::ViewsnapsPanel m_viewsnaps_panel;
		viewsnaps::ViewsnapsPage  m_viewsnaps_page;
		bool                      m_viewsnaps_ready{ };  // installed; available once the raw mouse read is hooked too (fixes_installed)

		// the recorded partner's waits in the level, for the run-finished panel (#1429).
		partner_sync::log_t m_partner_waits;

		// the update check (#385) runs on the leaderboard's worker, so it is
		// declared first: the worker stops before it goes.
		update_check::UpdateCheck m_update_check;

		// the boards (the leaderboards row): the leaderboard client and its
		// worker, what the CM browser and the menu show from it, the CM
		// browser's watch flow (its PB demo and board runs come back to it),
		// and the playback controls over any demo.
		Leaderboard              m_leaderboard;
		boards::Boards           m_boards;
		boards::DemoWatch        m_cm_watch;
		boards::PlaybackControls m_playback;
		std::string              m_demo_folder;  // <user data>/demos

		// the trigger editor and the trigger view (practice only), drawn in
		// the world through the engine bridge, and the Triggers page in Settings.
		triggers::TriggerTools m_trigger_tools;
		triggers::TriggersPage m_triggers_page;

		// the custom crosshair and portal indicator (#774), drawn on the
		// screen through the engine bridge in place of the stock parts
		// fixes/ hides; their options and preview are in Settings.
		crosshair::Crosshair m_crosshair;

		// Settings > About: the version and the client folder.
		settings::AboutPage m_about_page;

		// modpacks from <user data>/modpacks, mounted through the engine
		// bridge in Practice mode (#230), and their page in Settings.
		modpacks::Modpacks     m_modpacks;
		modpacks::ModpacksPage m_modpacks_page;

		// the pause menu, and the takeover of the game's own that opens it.
		pause::PauseScreen m_pause;
		PauseTakeover      m_pause_takeover;

		// the pre-run check (#611): what keeps an attempt from counting or
		// from showing as verified, with a fix for each.
		preflight::PreflightScreen m_preflight;

		// the SAR setup import's review (#1243).
		sar_import::SarImportScreen m_sar_import;
		sar_import::import_state_t  m_import;       // the last import, read at start, after Apply and Undo
		std::string                 m_import_note;  // the SAR setup row's note: when it was imported
		// the LiveSplit import (#1244): a row in Settings > General > Import
		// and the review screen it opens.
		livesplit_import::LivesplitImport m_livesplit_import;

		// the HUD layout editor, and which screens (bits in open_hud_editor's
		// order) it closed and brings back.
		hud::HudEditor m_hud_editor;
		std::uint32_t  m_hud_editor_return{ };
		// the game's own challenge mode stats popups (#167).
		HideCmPopup m_hide_cm_popup;
		// the game's own leaderboard upload, kept from a finish that doesn't count (#326).
		LeaderboardGuard m_leaderboard_guard;
		// the coop lobby, and the game's match session it drives (#143).
		coop_lobby::CoopLobbyScreen m_coop_lobby;
		MatchLobby                  m_match_lobby;
		// the coop link: a P2SR partner shares the host's timer (#104).
		coop::Link m_coop_link;
		// two P2SR players swap who hosts (#431).
		coop::HostSwap m_host_swap;
		// Solo Co-op's Switch robot key (#401).
		coop::RobotSwitch m_robot_switch;
		// co-op's partner view kept open (#935).
		coop::RemoteView m_remote_view;
		// practising a coop map with a recorded partner (#797).
		recorded_partner::RecordedPartner m_recorded_partner;
		// a player driven from a demo's inputs, test mode only (#915).
		recorded_partner::TestDrive m_test_drive;

		// a `map` typed or scripted in challenge mode leaves the map first (#158).
		MapFromChallenge m_map_from_challenge;
		// the client's console, and the takeover of the game's own panel (#276).
		console::Console m_console;
		ConsoleTakeover  m_console_takeover;
		// the client's chat feed and chat box, and the takeover of the game's (#989).
		chat::Chat   m_chat;
		ChatTakeover m_chat_takeover;
		// other server plugins (addons/*.vdf), kept out from the engine's
		// start (#933); what it kept out is told once the game is up.
		PluginBlock    m_plugin_block;
		StartupStages  m_startup_stages;
		StartupPicture m_startup_picture;
	};

	extern Client g_client;

}
