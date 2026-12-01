#include "frontend_signatures.h"

namespace p2sr::game {

	namespace {

		// Portal 2 on Linux. GCC gives IEngineVGui's and IPanel's virtual
		// destructor two slots, so every slot is one later than on Windows;
		// each has a note in docs/re/frontend.md.
		frontend_signatures_t portal2_linux( ) noexcept {
			frontend_signatures_t signatures{ };
			signatures.engine_vgui_get_panel_slot = 2;
			signatures.gameui_panel_type          = 0;
			signatures.panel_interface            = "VGUI_Panel009";
			signatures.panel_set_visible_slot     = 15;
			signatures.panel_is_visible_slot      = 16;
			signatures.panel_get_child_count_slot = 18;
			signatures.panel_get_child_slot       = 19;
			signatures.panel_get_name_slot        = 37;

			// IInputStackSystem derives from IAppSystem, which has no virtual
			// destructor, so it keeps the Windows slots, as the material
			// system's interface does. not yet checked against inputsystem.so
			// (#179).
			signatures.input_stack_interface               = "InputStackSystemVersion001";
			signatures.input_stack_push_slot               = 8;
			signatures.input_stack_enable_slot             = 10;
			signatures.input_stack_set_cursor_visible_slot = 11;
			signatures.input_stack_set_mouse_capture_slot  = 13;

			// the pause menu's takeover isn't found in client.so yet (#160):
			// without it the stock pause menu stays (docs/re/frontend.md).
			signatures.engine_vgui_is_game_ui_visible_slot = 3;
			// one later than on Windows, as GetPanel is. not yet checked
			// against engine.so (#187).
			signatures.engine_vgui_load_started_slot    = 22;
			signatures.engine_vgui_load_finished_slot   = 23;
			signatures.engine_vgui_update_progress_slot = 27;

			// the coop lobby (#219, docs/re/coop_lobby.md): the same interface
			// slots as on Windows (none of these interfaces has a virtual
			// destructor before them), checked in matchmaking.so and
			// libvstdlib.so.
			signatures.matchmaking_module             = "matchmaking.so";
			signatures.match_framework_interface      = "MATCHFRAMEWORK_001";
			signatures.match_framework_events_slot    = 10;
			signatures.match_framework_session_slot   = 12;
			signatures.match_framework_create_slot    = 15;
			signatures.match_framework_match_slot     = 16;
			signatures.match_framework_close_slot     = 18;
			signatures.match_events_subscribe_slot    = 0;
			signatures.match_events_unsubscribe_slot  = 1;
			signatures.match_session_system_data_slot = 0;
			signatures.match_session_settings_slot    = 1;
			signatures.match_session_update_slot      = 2;
			signatures.match_session_command_slot     = 3;
			signatures.key_values_system_export       = "KeyValuesSystem";
			signatures.key_values_symbol_slot         = 3;
			signatures.key_values_name_slot           = 4;
			signatures.key_values_symbol_case_slot    = 9;
			signatures.steam_api_module               = "libsteam_api.so";
			// GCC keeps an overloaded virtual's versions in declaration
			// order: Run( data ) first, as in matchmaking.so's
			// CCallbackManual< CMatchSteamInviteListener, GameLobbyJoinRequested_t >.
			signatures.steam_callback_run_slot        = 0;
			signatures.steam_callback_run_result_slot = 1;
			signatures.steam_callback_size_slot       = 2;

			// the console's takeover has no Linux values yet (#287): GCC's
			// destructor pair may move the slots, and engine.so and client.so
			// aren't checked. the console key still opens the client's
			// console; only a scripted showconsole or -console shows the
			// game's panel (docs/re/console.md).
			return signatures;
		}

	}

	// Portal 2 on Linux.
	const frontend_signatures_t& portal2_frontend_signatures( ) noexcept {
		static const frontend_signatures_t signatures{ portal2_linux( ) };
		return signatures;
	}

}
