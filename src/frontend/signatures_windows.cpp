#include "frontend_signatures.h"

namespace p2sr::game {

	namespace {

		// Portal 2 build 23973718 on Windows. every value has a note in docs/re/frontend.md.
		frontend_signatures_t portal2_windows( ) noexcept {
			frontend_signatures_t signatures{ };
			// clang-format off: a byte pattern stays one line.

			// the pause menu: CBaseModPanel::OnGameUIActivated in client.dll. the detour moves
			// push ebp; mov ebp, esp; push ecx; cmp dword [global], 0: 11 bytes, none relative.
			signatures.base_mod_panel_on_game_ui_activated          = "55 8B EC 51 83 3D ? ? ? ? 00 56 8B F1 74 20 A1 ? ? ? ? 83 78 30 00 74 15 8B 8E A4 04 00 00";
			signatures.base_mod_panel_on_game_ui_activated_prologue = 11;

			// the coop lobby needs no signatures, only interface slots and exports.
			signatures.matchmaking_module       = "matchmaking.dll";
			signatures.key_values_system_export = "KeyValuesSystem";
			signatures.steam_api_module         = "steam_api.dll";
			// MSVC puts the versions of an overloaded virtual in reverse order, so Run( data, io_failure,
			// call ) comes first, as in matchmaking's own CCallback< CMatchSteamInviteListener,
			// GameLobbyJoinRequested_t >.
			signatures.steam_callback_run_result_slot = 0;
			signatures.steam_callback_run_slot        = 1;
			signatures.steam_callback_size_slot       = 2;

			// the leaderboard guard: PlayerLocal::UpdateLeaderboardData in matchmaking.dll, the function
			// that logs "PlayerLocal::UpdateLeaderboardData for %s ...".
			signatures.player_local_update_leaderboard = "55 8B EC 83 EC 08 53 8B D9 8B 03 8B 50 08 89 5D F8 FF D2 50 68 ? ? ? ? FF 15 ? ? ? ? 8B 4D 08 83 C4 08 E8";

			// hide_cm_popup: client.dll's ChallengeModeCheatSession handler, which opens the leaderboard
			// window types 0x3b and 0xc before the dialog. the detour moves push ebp; mov ebp, esp; sub
			// esp, 0x38.
			signatures.challenge_mode_cheat_session          = "55 8B EC 83 EC 38 56 E8 ? ? ? ? 8B C8 E8 ? ? ? ? 6A 00 8D 45 FC 6A 01 50 C7 45 FC 3B 00 00 00 C7 45 F8 0C 00 00 00";
			signatures.challenge_mode_cheat_session_prologue = 6;

			// the chat takeover: CHudChat in client.dll. slot 22 formats a line and adds it to the chat,
			// and slot 23 opens the chat box for a mode, 1 for say and 2 for say_team.
			signatures.chat_type                    = ".?AVCHudChat@@";
			signatures.chat_printf_slot             = 22;
			signatures.chat_start_message_mode_slot = 23;
			signatures.chat_message_mode_offset     = 0x208;

			// the boot screen's stages: tier0.dll. the detour moves push ebp; mov ebp, esp; sub esp, 0x41c:
			// 9 bytes, none relative.
			signatures.startup_stage_export       = "COM_TimestampedLog";
			signatures.startup_stage_log          = "55 8B EC 81 EC ? ? 00 00 0F B6 05";
			signatures.startup_stage_log_prologue = 9;
			// clang-format on
			return signatures;
		}

	}

	// Portal 2 on Windows.
	const frontend_signatures_t& portal2_frontend_signatures( ) noexcept {
		static const frontend_signatures_t signatures{ portal2_windows( ) };
		return signatures;
	}

}
