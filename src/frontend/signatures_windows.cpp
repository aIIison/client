#include "frontend_signatures.h"

namespace p2sr::game {

	namespace {

		// Portal 2 build 23973718 on Windows; every value has a note in
		// docs/re/frontend.md.
		frontend_signatures_t portal2_windows( ) noexcept {
			frontend_signatures_t signatures{ };
			// clang-format off: a byte pattern stays one line.

			// client.dll: CBaseModPanel::OnGameUIActivated. push ebp; mov ebp,
			// esp; push ecx; cmp dword ptr [global], 0 are moved: 11 bytes,
			// no relative operand.
			signatures.base_mod_panel_on_game_ui_activated          = "55 8B EC 51 83 3D ? ? ? ? 00 56 8B F1 74 20 A1 ? ? ? ? 83 78 30 00 74 15 8B 8E A4 04 00 00";
			signatures.base_mod_panel_on_game_ui_activated_prologue = 11;

			// the coop lobby: no signatures, only interface slots and exports.
			signatures.matchmaking_module       = "matchmaking.dll";
			signatures.key_values_system_export = "KeyValuesSystem";
			signatures.steam_api_module         = "steam_api.dll";
			// MSVC puts an overloaded virtual's versions in reverse order, so
			// Run( data, io_failure, call ) comes first, as in matchmaking's own
			// CCallback< CMatchSteamInviteListener, GameLobbyJoinRequested_t >.
			signatures.steam_callback_run_result_slot = 0;
			signatures.steam_callback_run_slot        = 1;
			signatures.steam_callback_size_slot       = 2;

			// matchmaking.dll: PlayerLocal::UpdateLeaderboardData, which logs
			// "PlayerLocal::UpdateLeaderboardData for %s ..." and starts the
			// Steam leaderboard writes.
			signatures.player_local_update_leaderboard = "55 8B EC 83 EC 08 53 8B D9 8B 03 8B 50 08 89 5D F8 FF D2 50 68 ? ? ? ? FF 15 ? ? ? ? 8B 4D 08 83 C4 08 E8";

			// hide_cm_popup's cheated-run popup (docs/re/frontend.md):
			// client.dll's ChallengeModeCheatSession handler, which opens the
			// leaderboard window types 0x3b and 0xc before the dialog. The
			// moved bytes: push ebp; mov ebp, esp; sub esp, 0x38.
			signatures.challenge_mode_cheat_session          = "55 8B EC 83 EC 38 56 E8 ? ? ? ? 8B C8 E8 ? ? ? ? 6A 00 8D 45 FC 6A 01 50 C7 45 FC 3B 00 00 00 C7 45 F8 0C 00 00 00";
			signatures.challenge_mode_cheat_session_prologue = 6;

			// the chat takeover (docs/re/chat.md): client.dll's CHudChat
			// vtable, by its RTTI name. slot 22 formats a line and prints it
			// to the chat history (the SayText2 handler and the name-change
			// event reach it); slot 23 opens the chat box for a mode, 1 say
			// and 2 say_team (ClientModeShared::StartMessageMode calls it).
			signatures.chat_type                    = ".?AVCHudChat@@";
			signatures.chat_printf_slot             = 22;
			signatures.chat_start_message_mode_slot = 23;

			// tier0.dll: COM_TimestampedLog. push ebp; mov ebp, esp; sub esp,
			// 0x41c are moved: 9 bytes, no relative operand.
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
