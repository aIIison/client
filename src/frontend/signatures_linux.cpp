#include "frontend_signatures.h"

namespace p2sr::game {

	namespace {

		// Portal 2 on Linux; every value has a note in docs/re/frontend.md.
		frontend_signatures_t portal2_linux( ) noexcept {
			frontend_signatures_t signatures{ };
			// clang-format off: a byte pattern stays one line.

			// the pause menu's takeover (docs/re/frontend.md):
			// CBaseModPanel::OnGameUIActivated in client.so.
			signatures.base_mod_panel_on_game_ui_activated          = "83 EC 1C 8B 15 ? ? ? ? 8B 44 24 20 85 D2 74 0D 8B 15 ? ? ? ? 8B 4A 30 85 C9 75 22 8B 90 5C 04 00 00 85 D2 74 08 83 C4 1C C3";
			signatures.base_mod_panel_on_game_ui_activated_prologue = 9;
			// RunFrame's delayed activation: mov eax, ebx; call body.
			signatures.base_mod_panel_delayed_activation = "8B 3D ? ? ? ? 85 FF 74 0C A1 ? ? ? ? 8B 70 30 85 F6 75 1A 89 D8 E8";
			signatures.xref_base_mod_panel_delayed_call  = 24;
			signatures.base_mod_panel_body_jump          = 0x33;

			// the coop lobby (docs/re/coop_lobby.md): the same interface
			// slots as on Windows (none of these interfaces has a virtual
			// destructor before them), checked in matchmaking.so and
			// libvstdlib.so.
			signatures.matchmaking_module       = "matchmaking.so";
			signatures.key_values_system_export = "KeyValuesSystem";
			signatures.steam_api_module         = "libsteam_api.so";
			// GCC keeps an overloaded virtual's versions in declaration
			// order: Run( data ) first, as in matchmaking.so's
			// CCallbackManual< CMatchSteamInviteListener, GameLobbyJoinRequested_t >.
			signatures.steam_callback_run_slot        = 0;
			signatures.steam_callback_run_result_slot = 1;
			signatures.steam_callback_size_slot       = 2;

			// the leaderboard guard (docs/re/frontend.md): the function
			// that logs "PlayerLocal::UpdateLeaderboardData for %s ...", in
			// PlayerLocal's vtable slot 8 as on Windows.
			signatures.player_local_update_leaderboard =
			    "55 89 E5 57 56 53 83 EC 1C 8B 4D 08 8B 5D 0C 8B 01 89 4D DC 8B 40 08 3D ? ? ? ? 0F 85 ? ? ? ? 8D 41 14 83 EC 08 50 68 ? ? ? ? E8 ? ? ? ? 89 1C 24 E8";

			// hide_cm_popup's cheated-run popup
			// (docs/re/frontend.md): client.so's ChallengeModeCheatSession
			// handler, cdecl as on Windows, which opens the leaderboard
			// window types 0x3b and 0xc before the dialog. The moved bytes:
			// push esi; push ebx; sub esp, 0x44.
			signatures.challenge_mode_cheat_session          = "56 53 83 EC 44 E8 ? ? ? ? 83 EC 0C 50 E8 ? ? ? ? 83 C4 10 E8 ? ? ? ? 89 C3 E8 ? ? ? ? C7 44 24 0C 3B 00 00 00 83 EC 08 8D 54 24 14 52 50 E8 ? ? ? ? C7 44 24 20 0C 00 00 00";
			signatures.challenge_mode_cheat_session_prologue = 5;

			// the chat takeover (docs/re/chat.md): client.so's
			// CHudChat vtable, by its RTTI name. slot 25 is ChatPrintf (cdecl
			// varargs, this on the stack) and slot 26 StartMessageMode; the
			// Itanium vtable has more slots before them than Windows' 22 and 23.
			signatures.chat_type                    = "8CHudChat";
			signatures.chat_printf_slot             = 25;
			signatures.chat_start_message_mode_slot = 26;

			// the boot screen's stages (docs/re/boot.md):
			// libtier0.so's COM_TimestampedLog export, cdecl varargs as on
			// Windows. The moved bytes: push esi; push ebx; sub esp, 0x414.
			signatures.startup_stage_export       = "COM_TimestampedLog";
			signatures.startup_stage_log          = "56 53 81 EC ? ? 00 00 80 3D ? ? ? ? 00 0F B6 05";
			signatures.startup_stage_log_prologue = 8;
			// clang-format on
			return signatures;
		}

	}

	// Portal 2 on Linux.
	const frontend_signatures_t& portal2_frontend_signatures( ) noexcept {
		static const frontend_signatures_t signatures{ portal2_linux( ) };
		return signatures;
	}

}
