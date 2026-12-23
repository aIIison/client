#include "menus_part.h"

#include "boards/demo_watch.h"
#include "boards/playback.h"
#include "chat_takeover.h"
#include "console.h"
#include "coop/chat.h"
#include "coop/coop_lobby_screen.h"
#include "custom_actions/custom_actions_page.h"
#include "demos/demos_screen.h"
#include "feature_table.h"
#include "fullgame/fullgame_hud.h"
#include "game_options/game_options_screen.h"
#include "game_part.h"
#include "game_state.h"
#include "hud/hud_editor.h"
#include "import/livesplit_import.h"
#include "import/sar_import_screen.h"
#include "leaderboard_guard.h"
#include "load_hooks.h"
#include "loading/boot_screen.h"
#include "loading/loading_screen.h"
#include "match_lobby.h"
#include "modpacks/modpacks_page.h"
#include "mods_screen.h"
#include "recorded_partner/recorded_partner.h"
#include "run/run_mode.h"
#include "settings/about_page.h"
#include "settings/feature_settings.h"
#include "settings/settings_screen.h"
#include "startup_stages.h"
#include "triggers/trigger_tools.h"
#include "triggers/triggers_page.h"
#include "ui.h"
#include "ui_backend.h"
#include "update_check/update_check.h"
#include "viewsnaps/viewsnap_hud.h"
#include "viewsnaps/viewsnaps.h"
#include "viewsnaps/viewsnaps_page.h"
#include "viewsnaps/viewsnaps_panel.h"
#include "vulkan_layer.h"

#include <string>

namespace p2sr {

	namespace {
		// the console and the takeover of the game's own.
		bool start_console( Client& client ) {
			console::console_sources_t sources{ };
			sources.m_ui      = &client.ui( );
			sources.m_events  = &client.events( );
			sources.m_config  = &client.config( );
			sources.m_context = &client;
			sources.m_log     = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::console_log >;
			sources.m_commands =
			    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::visit_console_commands >;
			// the game's own argument completion, map names for map say.
			sources.m_arguments =
			    member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::visit_command_arguments >;
			sources.m_apply = []( void* context, const char* line ) {
				static_cast< Client* >( context )->run_command( line );
			};
			sources.m_value   = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::console_variable >;
			sources.m_binding = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::key_binding >;
			// echoed the way the game's console echoes what is typed.
			sources.m_run = []( void* context, const char* line ) {
				console_print( "] %s\n", line );
				static_cast< Client* >( context )->run_command( line );
			};
			// it pauses a level as the stock console does: the stock
			// ShowConsole's own GameUI activation, with no menu over it, and
			// gameui_hide (the stock resume) when it closes.
			sources.m_pause = []( void* context ) {
				auto&               client = *static_cast< Client* >( context );
				const game_state_t& state  = client.game_state( );
				return state.m_map[ 0 ] && !state.m_loading && !client.menus( ).m_pause_takeover.game_ui_visible( ) &&
				       client.menus( ).m_console_takeover.pause_game( );
			};
			// HideGameUI at once, as the stock panel's own close runs
			// gameui_hide at once; queued only without the slot.
			sources.m_resume = []( void* context ) {
				auto& client = *static_cast< Client* >( context );
				if( client.menus( ).m_pause_takeover.game_ui_visible( ) && !client.menus( ).m_pause.showing( ) &&
				    !client.menus( ).m_console_takeover.resume_game( ) )
					client.menus( ).resume_game( );
			};
			// in a running level with no screen up, the console key's own
			// bind opens the console through the takeover, as the stock key
			// opens the stock console.
			sources.m_key_to_game = []( void* context ) {
				auto&               client = *static_cast< Client* >( context );
				const game_state_t& state  = client.game_state( );
				return state.m_map[ 0 ] && !state.m_loading && client.feature_active( feature_t::console ) &&
				       client.menus( ).m_console_takeover.hooked( ) && !UiBackend::instance( ).wants_input( ) &&
				       !client.menus( ).m_pause_takeover.game_ui_visible( );
			};
			sources.m_history_path = client.user_data( ) + "/console_history.txt";
			if( !client.menus( ).m_console.install( sources ) )
				return false;

			UiBackend::instance( ).set_shortcut_listener( &console::Console::on_shortcut, &client.menus( ).m_console );
			if( !ConsoleTakeover::supported( ) ) {
				client.require( false, "console: the game's console panel can't be hidden on this OS yet; the "
				                       "console key opens the client's console" );
				return true;
			}

			ConsoleTakeover::sources_t takeover{ };
			takeover.m_events  = &client.events( );
			takeover.m_context = &client;
			takeover.m_open    = []( void* context ) {
                auto& client = *static_cast< Client* >( context );
                return client.feature_active( feature_t::console ) && client.menus( ).m_console.open( );
			};
			// the client's console still opens with its key; only a scripted
			// showconsole may show the game's panel then.
			takeover.m_failed = []( void* context, const char* why ) {
				static_cast< Client* >( context )->require( false, ( std::string{ "console: " } + why ).c_str( ) );
			};
			// toggleconsole closes a console that paused, as it closes the
			// stock panel: HideConsole, then its own HideGameUI.
			takeover.m_holding = []( void* context ) {
				return static_cast< Client* >( context )->menus( ).m_console.holding_pause( );
			};
			takeover.m_hide = []( void* context ) {
				static_cast< Client* >( context )->menus( ).m_console.close_for_game( );
			};
			return client.menus( ).m_console_takeover.install( takeover );
		}
	}

	// the client's console: the game's console output, captured
	// by the engine bridge, and the game's console underneath. the
	// console key opens it through the UI's shortcut listener over every
	// screen; the takeover sends showconsole, toggleconsole and -console
	// to it, so the game's panel never shows. without the capture it
	// doesn't open and the game's own console stays (p2sr_status says why).
	void MenusPart::install_console( ) {
		m_client->require_ui( feature_t::console, console::Console::document, &start_console );
	}
}
