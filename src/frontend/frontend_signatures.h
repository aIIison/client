#pragma once

#include <cstddef>

namespace p2sr::game {

	// what frontend/ needs to know of the game, for the running OS. null or 0 means the OS has none, and
	// what needs it stays off, or the game's own version stays, as p2sr_status says. signatures_windows.cpp
	// and signatures_linux.cpp have the values, and docs/re/frontend.md a note on each. vgui's interface
	// slots are in engine_signatures_t.
	struct frontend_signatures_t {
		// the pause menu: CBaseModPanel::OnGameUIActivated in the client. it is the last thing Esc does,
		// once the game has paused, and opens the stock menu.
		const char* base_mod_panel_on_game_ui_activated{ };
		std::size_t base_mod_panel_on_game_ui_activated_prologue{ };

		// only for GCC: there CBaseModPanel::RunFrame doesn't always go through that function. for a
		// delayed activation it calls the function's body directly, with this in eax. the call is at
		// xref_base_mod_panel_delayed_call, and has to go where the function's own jump ( E9, at
		// base_mod_panel_body_jump ) goes.
		const char*    base_mod_panel_delayed_activation{ };
		std::ptrdiff_t xref_base_mod_panel_delayed_call{ };
		std::ptrdiff_t base_mod_panel_body_jump{ };

		// the coop lobby (docs/re/coop_lobby.md): the module with the game's match framework, whose
		// interfaces' slots are in engine/interfaces/match.h. without it the stock coop menu stays.
		const char* matchmaking_module{ };

		// the vstdlib export that returns the KeyValues symbols, whose slots are in
		// engine/interfaces/key_values_system.h.
		const char* key_values_system_export{ };

		// the game's Steam library, whose C exports the lobby uses for invites and friends. null: no
		// invites.
		const char* steam_api_module{ };

		// the slots of a Steam callback object (CCallbackBase), which the lobby builds to hear of invites:
		// Run( data ), Run( data, io_failure, call ) and GetCallbackSizeBytes( ). the compiler decides
		// their order.
		std::size_t steam_callback_run_slot{ };
		std::size_t steam_callback_run_result_slot{ };
		std::size_t steam_callback_size_slot{ };

		// the leaderboard guard: matchmaking's PlayerLocal::UpdateLeaderboardData( KeyValues* ), which
		// uploads a finish to the game's Steam leaderboards, and is hooked through its one vtable slot.
		// null: an illegal finish can't be kept from the boards.
		const char* player_local_update_leaderboard{ };

		// hide_cm_popup: the client's handler of the ChallengeModeCheatSession message, a cdecl void(
		// bf_read& ), which opens the stock dialog about a run with cheats.
		const char* challenge_mode_cheat_session{ };
		std::size_t challenge_mode_cheat_session_prologue{ };

		// the chat takeover (docs/re/chat.md): the RTTI name of the client's CHudChat, and two of its
		// slots. ChatPrintf( player, filter, format, ... ), a cdecl method, prints every chat line.
		// StartMessageMode( mode ) is what the say and say_team binds call.
		const char* chat_type{ };
		std::size_t chat_printf_slot{ };
		std::size_t chat_start_message_mode_slot{ };

		// the boot screen's stages (docs/re/boot.md): tier0's cdecl COM_TimestampedLog( format, ... ),
		// which every module calls at each step of its start-up. the export has to match startup_stage_log.
		// null: the bar moves only with the client's own steps.
		const char* startup_stage_export{ };
		const char* startup_stage_log{ };
		std::size_t startup_stage_log_prologue{ };
	};

	// Portal 2's values for the running OS.
	const frontend_signatures_t& portal2_frontend_signatures( ) noexcept;

}
