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
			// system's interface does; read from inputsystem.so's vtable (#179,
			// docs/re/frontend.md).
			signatures.input_stack_interface               = "InputStackSystemVersion001";
			signatures.input_stack_push_slot               = 8;
			signatures.input_stack_enable_slot             = 10;
			signatures.input_stack_set_cursor_visible_slot = 11;
			signatures.input_stack_set_mouse_capture_slot  = 13;

			// the pause menu's takeover (#160, docs/re/frontend.md):
			// CBaseModPanel::OnGameUIActivated in client.so, and IsGameUIVisible
			// one slot after GetPanel in engine.so.
			signatures.base_mod_panel_on_game_ui_activated          = "83 EC 1C 8B 15 ? ? ? ? 8B 44 24 20 85 D2 74 0D 8B 15 ? ? ? ? 8B 4A 30 85 C9 75 22 8B 90 5C 04 00 00 85 D2 74 08 83 C4 1C C3";
			signatures.base_mod_panel_on_game_ui_activated_prologue = 9;
			signatures.engine_vgui_is_game_ui_visible_slot          = 3;
			// RunFrame's delayed activation: mov eax, ebx; call body (#273).
			signatures.base_mod_panel_delayed_activation = "8B 3D ? ? ? ? 85 FF 74 0C A1 ? ? ? ? 8B 70 30 85 F6 75 1A 89 D8 E8";
			signatures.xref_base_mod_panel_delayed_call  = 24;
			signatures.base_mod_panel_body_jump          = 0x33;
			// one later than on Windows, as GetPanel is; read from engine.so's
			// VEngineVGui001 vtable (#187, docs/re/frontend.md).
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

			// the leaderboard guard (#342, docs/re/frontend.md): the function
			// that logs "PlayerLocal::UpdateLeaderboardData for %s ...", in
			// PlayerLocal's vtable slot 8 as on Windows.
			signatures.player_local_update_leaderboard =
			    "55 89 E5 57 56 53 83 EC 1C 8B 4D 08 8B 5D 0C 8B 01 89 4D DC 8B 40 08 3D ? ? ? ? 0F 85 ? ? ? ? 8D 41 14 83 EC 08 50 68 ? ? ? ? E8 ? ? ? ? 89 1C 24 E8";

			// the console's takeover (#287, docs/re/console.md): one slot later
			// than on Windows in both interfaces, after GCC's destructor pair.
			signatures.engine_vgui_show_console_slot = 17;
			signatures.game_console_interface        = "GameConsole004";
			signatures.game_console_activate_slot    = 2;
			signatures.game_console_hide_slot        = 4;
			signatures.game_console_is_visible_slot  = 6;

			// hide_cm_popup's cheated-run popup (#489, #508,
			// docs/re/frontend.md): client.so's ChallengeModeCheatSession
			// handler, cdecl as on Windows, which opens the leaderboard
			// window types 0x3b and 0xc before the dialog. The moved bytes:
			// push esi; push ebx; sub esp, 0x44.
			signatures.challenge_mode_cheat_session          = "56 53 83 EC 44 E8 ? ? ? ? 83 EC 0C 50 E8 ? ? ? ? 83 C4 10 E8 ? ? ? ? 89 C3 E8 ? ? ? ? C7 44 24 0C 3B 00 00 00 83 EC 08 8D 54 24 14 52 50 E8 ? ? ? ? C7 44 24 20 0C 00 00 00";
			signatures.challenge_mode_cheat_session_prologue = 5;
			return signatures;
		}

	}

	// Portal 2 on Linux.
	const frontend_signatures_t& portal2_frontend_signatures( ) noexcept {
		static const frontend_signatures_t signatures{ portal2_linux( ) };
		return signatures;
	}

}
