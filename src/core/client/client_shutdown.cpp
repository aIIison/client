#include "client.h"

#include "config.h"
#include "coop_part.h"
#include "demos_part.h"
#include "events.h"
#include "game_modules.h"
#include "game_part.h"
#include "hud_part.h"
#include "import_part.h"
#include "loading_part.h"
#include "menus_part.h"
#include "mods_part.h"
#include "os.h"
#include "run_part.h"
#include "settings_part.h"
#include "tools_part.h"
#include "ui.h"
#include "ui_backend.h"
#include "vulkan_layer.h"

// the client's shutdown. the order matters: each step says what it needs of the ones after it.
namespace p2sr {

	void Client::shutdown( ) {
		if( !m_started )
			return;

		// stop_core (core_start.h) calls this once the game's main has returned: the game has unloaded its modules,
		// and every CommandWrap, hook and patch below leaves that memory alone (ModuleWatch). so the order here only
		// follows what the features need of each other.
		remove_game_side( );
		remove_pages_and_tools( );
		remove_mods_and_fixes( );
		remove_level_screens( );
		remove_menus( );
		remove_run( );
		remove_services( );

		// nothing is installed any more.
		m_available.fill( false );
		m_started = false;
	}

	void Client::remove_game_side( ) {
		// the options the player ends the session with, before the engine goes.
		settings( ).remember_options( );

		for( game_options::RememberedCvar& option : settings( ).m_remembered )
			option.remove( );

		settings( ).m_cvar_rows.remove( );

		// the engine bridge goes first: no game event reaches a feature that is being removed. features go next,
		// in the reverse of their install order, so none of them runs against the shared services below after
		// they are gone.
		game( ).m_engine.remove( );
		m_events.remove_listeners( this );
	}

	void Client::remove_pages_and_tools( ) {
		// the pages in Settings' navigation, and what follows the settings' rows.
		tools( ).m_viewsnaps_page.remove( );
		tools( ).m_viewsnaps_panel.remove( );
		settings( ).m_custom_actions_page.remove( );
		settings( ).m_custom_actions.remove( );
		settings( ).m_feature_settings.remove( );
		m_config.remove_listener( member_callback< &Client::follow_console_details >, this );
		m_config.remove_listener( &SettingsPart::follow_placed_option, this );

		// the guard asks the timer and run mode, so it goes before them.
		run( ).m_leaderboard_guard.remove( );

		// the badge goes to the HUD and the menu, so it goes before them.
		run( ).m_run_mode.remove( );

		// every badge stops opening the pre-run check before it goes.
		g_badge_click = { };
		menus( ).m_preflight.remove( );

		// the LiveSplit import's screen and row go before the settings and the UI; a write it queued lands when
		// the store closes.
		imports( ).m_livesplit_import.remove( );

		// the trigger tools hold world shapes and a page in Settings, so they go before the settings and the UI.
		tools( ).m_triggers_page.remove( );
		tools( ).m_trigger_tools.remove( );
		hud( ).m_crosshair.remove( );

		// About sits in Settings' navigation like the pages above. the update check's frame listener goes with
		// it; its task on the leaderboard's worker ends when the worker stops below.
		settings( ).m_update_check.remove( );
		settings( ).m_about.remove( );
	}

	void Client::remove_mods_and_fixes( ) {
		// mods next: they hold HUD elements in the HUD's registry, settings listeners and store writes, so they
		// unload before any feature or service they use. their page goes with them.
		mods( ).m_mods_screen.remove( );
		mods( ).m_mods.stop( );

		// the modpacks' page asks them; their worker stops. the bridge, gone above, took their VPKs out while the
		// file system was loaded.
		mods( ).m_modpacks_page.remove( );
		mods( ).m_modpacks.remove( );

		// the game options pages sit in Settings' navigation like the Mods page.
		settings( ).m_game_options.remove( );

		// the fixes take their patches out. after the game's own shutdown they are out already (GamePart::game_quits), and
		// its modules may be gone: those aren't touched.
		if( os::find_module( sdk::module_files::client ) ) {
			m_components->remove( stage_t::display );
			m_components->remove( stage_t::first_frame );
		}

		// the plugin block's call goes back; the engine loads no more plugins by now.
		game( ).m_plugin_block.remove( );

		// a recording still running stops when the game disconnects; Demos moves what it has and its worker
		// finishes.
		demos( ).m_demos.remove( );

		// after the demos: a recording's signature went on their worker, and the mods are gone by now.
		demos( ).remove_stamps( );
	}

	void Client::remove_level_screens( ) {
		// the load hooks call the loading screen and hide_stock_menu, so they come out first.
		loading( ).m_load_hooks.remove( );
		loading( ).m_loading.remove( );
		loading( ).m_switching.remove( );
		game( ).m_hide_stock_menu.remove( );
		game( ).m_hide_cm_popup.remove( );
		game( ).m_map_from_challenge.remove( );
		game( ).m_demo_from_map.remove( );
		game( ).m_noclip_guard.remove( );

		// it only listens to frames; the UI it asks stays until the end.
		game( ).m_menu_cursor.remove( );

		// the takeover opens the pause menu, so its detour goes first; the pause menu opens the settings screen
		// and restarts through restart.
		menus( ).m_pause_takeover.remove( );
		menus( ).m_session_panel.remove( );
		menus( ).m_pause.remove( );

		// the chat's takeover hands lines and binds to the chat, so it goes first.
		coop( ).m_chat_takeover.remove( );
		coop( ).m_chat.remove( );

		// the takeover opens the console, so its hooks go first; the console's key reaches it through the UI
		// backend, which stops calling it here.
		menus( ).m_console_takeover.remove( );

		if( UiBackend::alive( ) )
			UiBackend::instance( ).set_shortcut_listener( nullptr, nullptr );

		menus( ).m_console.remove( );

		// the host swap acts through the match lobby and the link, so it stops hearing frames and lines first.
		m_events.remove_listener< frame_event_t >( coop_callback< &CoopPart::host_swap_frame >, this );
		m_events.remove_listener< frame_event_t >( &SettingsPart::held_keys_frame, this );
		m_events.remove_listener< frame_event_t >( &SettingsPart::preload_frame, this );
		coop( ).m_coop_link.set_swap_listener( nullptr, nullptr );
		coop( ).m_coop_link.set_spawn_listener( nullptr, nullptr );
		coop( ).m_coop_link.set_workshop_listener( nullptr );
		coop( ).m_coop_link.set_mode_listener( nullptr, nullptr );
		coop( ).m_coop_link.set_restart_listener( nullptr, nullptr );
		coop( ).m_coop_link.set_restart_answer_listener( nullptr, nullptr );
		coop( ).m_coop_link.set_teleport_listener( nullptr, nullptr );
		coop( ).m_coop_link.set_teleport_answer_listener( nullptr, nullptr );
		coop( ).m_host_swap.set_actions( { } );

		// the match lobby tells the lobby screen of changes, so it goes first; it leaves any session to the game,
		// which ends it at its own shutdown.
		coop( ).m_community_hold.remove( );
		coop( ).m_lobby_gate.remove( );
		coop( ).m_match_lobby.remove( );
		coop( ).m_coop_lobby.remove( );
		coop( ).m_workshop_item.stop( );
	}

	void Client::remove_menus( ) {
		// the menu and the HUD read the timer and the triggers split it, so the timer goes last of them, before
		// the store it records into. the browser reads the session stats and the store, and the menu opens it.
		menus( ).m_workshop_finish.remove( );
		menus( ).m_cm_finish.remove( );
		menus( ).m_cm.remove( );

		// the browser's watch flow opens it again, and the controls run engine commands, so both go with the
		// browser.
		demos( ).m_cm_watch.remove( );
		demos( ).m_playback.remove( );
		menus( ).m_partner_screen.remove( );
		menus( ).m_fullgame_menu.remove( );
		menus( ).m_practice.remove( );
		menus( ).m_workshop_page.remove( );
		menus( ).m_workshop_details.remove( );
		menus( ).m_workshop_download.remove( );
		menus( ).m_workshop_here.remove( );

		// the Demos screen deletes through Demos (removed above); a Delete after that just fails, since it needs
		// Demos' worker.
		demos( ).m_demos_screen.remove( );
		m_components->remove( stage_t::menus );
		menus( ).m_menu.remove( );
		menus( ).m_player_card.remove( );

		// the boards after the screens that ask them; the leaderboard's worker stops before the store its cache
		// writes into.
		menus( ).m_boards.remove( );
		menus( ).m_leaderboard.remove( );

		// its work ran on that worker.
		menus( ).m_board_submit.remove( );

		// the HUD layout editor edits the HUD's registry.
		hud( ).m_hud_editor.remove( );

		// the fullgame element sits in the HUD's registry and reads the fullgame timer, so it goes before both.
		hud( ).m_fullgame_hud.remove( );
		tools( ).m_viewsnaps.remove( );
		hud( ).m_viewsnap_hud.remove( );
		hud( ).m_takeover_hud.remove( );
		game( ).m_engine.captions( ).listen( nullptr, nullptr );
		hud( ).m_subtitles.remove( );
		hud( ).m_subtitle_hud.remove( );
		m_components->remove( stage_t::hud );
		hud( ).m_hud.remove( );
	}

	void Client::remove_run( ) {
		// the split triggers, and the installs of the shipped sets.
		tools( ).m_triggers.remove( );
		tools( ).m_base_triggers.stop( );
		tools( ).m_base_viewsnaps.stop( );

		// the session stats read the timer's attempts.
		run( ).m_attempts.remove( );

		// restart reads the timer.
		run( ).m_restart.remove( );
		run( ).m_instant_restart.remove( );
		tools( ).m_practice_tools.remove( );

		// they hand the players' controls back before the bridge goes.
		run( ).m_takeover.remove( );
		coop( ).m_test_drive.remove( );
		coop( ).m_partner_session.remove( );
		coop( ).m_recorded_partner.remove( );
		coop( ).m_partner_sets.remove( );

		// the partner view's setting listener goes before the config does.
		coop( ).m_remote_view.remove( );

		// they read the timer, so they go before it.
		m_components->remove( stage_t::run );

		// the coop link follows the timer; the bridge, removed first, no longer calls it.
		coop( ).m_coop_link.remove( );

		// it starts the watched run, and puts sv_alternateticks back.
		demos( ).m_demo_start.remove( );
		DemoPlayer::set_command_filter( nullptr, nullptr );
		demos( ).m_demo_commands.remove( );

		// it hands the timer a watched demo's splits.
		demos( ).m_watched_run.remove( );
		run( ).m_timer.remove( );

		// the fullgame timer and the workshop maps' record into the store too.
		run( ).m_workshop.remove( );
		run( ).m_fullgame.remove( );
	}

	void Client::remove_services( ) {
		// screens and HUD elements reference feature data models.
		m_ui.close_all( );

		// what the session changed, the removed features' last values included; stop_core waits for the write.
		m_config.save( );

		// the display adjustments' passes run from the render hook, so they leave it first (already out when the
		// game's client shutdown ran).
		game( ).m_render.set_display( nullptr );

		// nothing writes into the frame trace any more.
		game( ).m_render.set_frame_trace( nullptr );
		vulkan_layer( ).set_metrics( nullptr );
		vulkan_layer( ).set_window_vsync( false );
		game( ).m_render.set_present_timing( nullptr );
		game( ).m_mouse_messages.stop( );
		game( ).m_display.remove( );

		// the render hook stops drawing and shuts RmlUi down before the store goes, and after every feature that
		// owns a screen.
		game( ).m_render.remove( );

		// at process exit the backend may be gone before the client.
		if( UiBackend::alive( ) )
			UiBackend::instance( ).set_screen_lines( nullptr );

		// the store finishes its queued writes last, after every feature that records attempts or demos is
		// removed.
		m_store.close( );
	}
}
