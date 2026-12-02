#include "frontend_signatures.h"

namespace p2sr::game {

	namespace {

		// Portal 2 build 23973718 on Windows; every value has a note in
		// docs/re/frontend.md.
		frontend_signatures_t portal2_windows( ) noexcept {
			frontend_signatures_t signatures{ };
			signatures.engine_vgui_get_panel_slot = 1;
			signatures.gameui_panel_type          = 0;
			signatures.panel_interface            = "VGUI_Panel009";
			signatures.panel_set_visible_slot     = 14;
			signatures.panel_is_visible_slot      = 15;
			signatures.panel_get_child_count_slot = 17;
			signatures.panel_get_child_slot       = 18;
			signatures.panel_get_name_slot        = 36;

			signatures.input_stack_interface               = "InputStackSystemVersion001";
			signatures.input_stack_push_slot               = 8;
			signatures.input_stack_enable_slot             = 10;
			signatures.input_stack_set_cursor_visible_slot = 11;
			signatures.input_stack_set_mouse_capture_slot  = 13;
			// client.dll: CBaseModPanel::OnGameUIActivated. push ebp; mov ebp,
			// esp; push ecx; cmp dword ptr [global], 0 are moved: 11 bytes,
			// no relative operand.
			signatures.base_mod_panel_on_game_ui_activated          = "55 8B EC 51 83 3D ? ? ? ? 00 56 8B F1 74 20 A1 ? ? ? ? 83 78 30 00 74 15 8B 8E A4 04 00 00";
			signatures.base_mod_panel_on_game_ui_activated_prologue = 11;
			signatures.engine_vgui_is_game_ui_visible_slot          = 2;
			signatures.engine_vgui_load_started_slot                = 21;
			signatures.engine_vgui_load_finished_slot               = 22;
			signatures.engine_vgui_update_progress_slot             = 26;

			// the coop lobby: no signatures, only interface slots and exports.
			signatures.matchmaking_module             = "matchmaking.dll";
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
			signatures.steam_api_module               = "steam_api.dll";
			// MSVC puts an overloaded virtual's versions in reverse order, so
			// Run( data, io_failure, call ) comes first, as in matchmaking's own
			// CCallback< CMatchSteamInviteListener, GameLobbyJoinRequested_t >.
			signatures.steam_callback_run_result_slot = 0;
			signatures.steam_callback_run_slot        = 1;
			signatures.steam_callback_size_slot       = 2;

			// the console's takeover: interface slots only.
			signatures.engine_vgui_show_console_slot = 16;
			signatures.game_console_interface        = "GameConsole004";
			signatures.game_console_activate_slot    = 1;
			signatures.game_console_hide_slot        = 3;
			signatures.game_console_is_visible_slot  = 5;

			// matchmaking.dll: PlayerLocal::UpdateLeaderboardData, which logs
			// "PlayerLocal::UpdateLeaderboardData for %s ..." and starts the
			// Steam leaderboard writes.
			signatures.player_local_update_leaderboard = "55 8B EC 83 EC 08 53 8B D9 8B 03 8B 50 08 89 5D F8 FF D2 50 68 ? ? ? ? FF 15 ? ? ? ? 8B 4D 08 83 C4 08 E8";

			// hide_cm_popup's cheated-run popup (#489, docs/re/frontend.md):
			// client.dll's ChallengeModeCheatSession handler, which opens the
			// leaderboard window types 0x3b and 0xc before the dialog. The
			// moved bytes: push ebp; mov ebp, esp; sub esp, 0x38.
			signatures.challenge_mode_cheat_session          = "55 8B EC 83 EC 38 56 E8 ? ? ? ? 8B C8 E8 ? ? ? ? 6A 00 8D 45 FC 6A 01 50 C7 45 FC 3B 00 00 00 C7 45 F8 0C 00 00 00";
			signatures.challenge_mode_cheat_session_prologue = 6;
			return signatures;
		}

	}

	// Portal 2 on Windows.
	const frontend_signatures_t& portal2_frontend_signatures( ) noexcept {
		static const frontend_signatures_t signatures{ portal2_windows( ) };
		return signatures;
	}

}
