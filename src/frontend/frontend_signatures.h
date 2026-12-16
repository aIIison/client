#pragma once

#include <cstddef>

namespace p2sr::game {

	// everything frontend/ scans for, apart from vgui's interface slots, which
	// are in engine_signatures_t. the values for the running OS are in
	// frontend/signatures_windows.cpp and frontend/signatures_linux.cpp; a
	// null or zero value means unavailable on that OS, and whatever needs it
	// stays off. every value has a note in docs/re/frontend.md.
	struct frontend_signatures_t {
		// the pause menu (task 3.14). CBaseModPanel::OnGameUIActivated in the
		// client module: the GameUI's last step on Esc, which opens the
		// stock in-game menu once the game has paused. its first
		// whole instructions are moved to the detour's trampoline.
		const char* base_mod_panel_on_game_ui_activated{ };
		std::size_t base_mod_panel_on_game_ui_activated_prologue{ };

		// GCC only (#273): CBaseModPanel::RunFrame has the activation's delay
		// check inlined and, for a delayed activation, calls the body (this
		// in eax) directly instead of the detoured function. The call is at
		// xref_base_mod_panel_delayed_call in base_mod_panel_delayed_activation;
		// its target must be the body the detoured function jumps to (the E9
		// at base_mod_panel_body_jump). null on Windows, where RunFrame calls
		// the detoured function.
		const char*    base_mod_panel_delayed_activation{ };
		std::ptrdiff_t xref_base_mod_panel_delayed_call{ };
		std::ptrdiff_t base_mod_panel_body_jump{ };

		// the coop lobby (#143, docs/re/coop_lobby.md): the game's match
		// framework comes from matchmaking's CreateInterface, and its
		// interfaces' vtable slots are named in engine/interfaces/match.h. a
		// null module leaves the lobby off, and the stock coop flow stays.
		const char* matchmaking_module{ };
		// vstdlib's KeyValues symbol table, through the export that returns
		// it; its slots are in engine/interfaces/key_values_system.h.
		const char* key_values_system_export{ };
		// the game's Steam API library; the lobby uses its flat C exports for
		// invites and the friends list. null: no invites from the lobby.
		const char* steam_api_module{ };
		// the slots of a Steam callback object (CCallbackBase), which the
		// lobby builds to hear of invites: Run( data ), Run( data, io_failure,
		// call ) and GetCallbackSizeBytes( ). their order is the compiler's.
		std::size_t steam_callback_run_slot{ };
		std::size_t steam_callback_run_result_slot{ };
		std::size_t steam_callback_size_slot{ };

		// the leaderboard guard (#326, docs/re/frontend.md, "The challenge
		// mode leaderboard upload"): matchmaking's
		// PlayerLocal::UpdateLeaderboardData( KeyValues* ), where the
		// server's write_leaderboard reaches the game's Steam leaderboard
		// upload. hooked through its one vtable slot. null: an illegal
		// finish can't be kept from the boards, and p2sr_status says so.
		const char* player_local_update_leaderboard{ };

		// hide_cm_popup's cheated-run popup (#489, docs/re/frontend.md,
		// "The cheated-run popup"): the client's handler of the
		// ChallengeModeCheatSession user message, a cdecl
		// void( bf_read& ) that opens the stock "cheated" dialog, detoured
		// past its first whole instructions. null: that popup stays, and
		// p2sr_status says so.
		const char* challenge_mode_cheat_session{ };
		std::size_t challenge_mode_cheat_session_prologue{ };

		// the chat takeover (#989, docs/re/chat.md): the client's CHudChat,
		// found by its RTTI name, and two slots of its vtable:
		// ChatPrintf( player, filter, format, ... ), a cdecl varargs method
		// every chat line goes through, and StartMessageMode( mode ), which
		// the say and say_team binds reach. null or 0: the game's own chat
		// stays, and p2sr_status says so.
		const char* chat_type{ };
		std::size_t chat_printf_slot{ };
		std::size_t chat_start_message_mode_slot{ };

		// the boot screen's stages (#1226, docs/re/boot.md): tier0's
		// COM_TimestampedLog( format, ... ) export, a cdecl varargs function
		// every module calls at each step of its start-up, detoured past its
		// first whole instructions (no relative operand). checked against
		// startup_stage_log before it is moved. null: the boot screen's bar
		// moves only with the client's own milestones.
		const char* startup_stage_export{ };
		const char* startup_stage_log{ };
		std::size_t startup_stage_log_prologue{ };
	};

	// Portal 2's values for the running OS.
	const frontend_signatures_t& portal2_frontend_signatures( ) noexcept;

}
