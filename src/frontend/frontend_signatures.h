#pragma once

#include <cstddef>

namespace p2sr::game {

	// everything frontend/ needs from the game: the front-end trims (task
	// 2.6), the menu cursor (#177), the pause menu's takeover (task 3.14),
	// the load hooks (#172), the coop lobby (#143) and the console's
	// takeover (#276). the values for the
	// running OS are in frontend/signatures_windows.cpp
	// and frontend/signatures_linux.cpp; a null or zero value means
	// unavailable on that OS, and whatever needs it stays off. every value has
	// a note in docs/re/frontend.md.
	struct frontend_signatures_t {
		// IEngineVGui::GetPanel( VGuiPanel_t ), and the panel type the walk
		// starts from: the root, which holds every panel, CBaseModPanel (the
		// main menu's owner) among them.
		std::size_t engine_vgui_get_panel_slot{ };
		int         gameui_panel_type{ };

		// vgui2's IPanel (VGUI_Panel009). every method takes the panel's
		// VPANEL handle first.
		const char* panel_interface{ };
		std::size_t panel_set_visible_slot{ };
		std::size_t panel_is_visible_slot{ };
		std::size_t panel_get_child_count_slot{ };
		std::size_t panel_get_child_slot{ };
		std::size_t panel_get_name_slot{ };

		// the input system's IInputStackSystem: a stack of input contexts,
		// each with its own cursor visibility and mouse capture; the topmost
		// enabled one decides the cursor. the menu cursor pushes one of its
		// own (visible, not captured) and enables it while a client screen
		// is open.
		const char* input_stack_interface{ };
		std::size_t input_stack_push_slot{ };
		std::size_t input_stack_enable_slot{ };
		std::size_t input_stack_set_cursor_visible_slot{ };
		std::size_t input_stack_set_mouse_capture_slot{ };
		// the pause menu (task 3.14). CBaseModPanel::OnGameUIActivated in the
		// client module: the GameUI's last step on Esc, which opens the
		// stock in-game menu once the game has paused. its first
		// whole instructions are moved to the detour's trampoline.
		const char* base_mod_panel_on_game_ui_activated{ };
		std::size_t base_mod_panel_on_game_ui_activated_prologue{ };

		// IEngineVGui::IsGameUIVisible( ): the engine's GameUI is up (the
		// game paused for it) until gameui_hide or Esc hides it again.
		std::size_t engine_vgui_is_game_ui_visible_slot{ };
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

		// IEngineVGui's loading screen methods (VEngineVGui001), which the
		// engine calls on the main thread for every load:
		// OnLevelLoadingStarted( const char* level, bool local_server ) from
		// the start of the loading plaque, OnLevelLoadingFinished( ) from its
		// end, and UpdateProgressBar( int stage ) as the load moves on.
		std::size_t engine_vgui_load_started_slot{ };
		std::size_t engine_vgui_load_finished_slot{ };
		std::size_t engine_vgui_update_progress_slot{ };
		// the coop lobby (#143, docs/re/coop_lobby.md): the game's match
		// framework, reached through matchmaking's CreateInterface, and the
		// slots of it and its interfaces the lobby calls. a null module
		// leaves the lobby off, and the stock coop flow stays.
		const char* matchmaking_module{ };
		const char* match_framework_interface{ };
		std::size_t match_framework_events_slot{ };   // GetEventsSubscription( )
		std::size_t match_framework_session_slot{ };  // GetMatchSession( )
		std::size_t match_framework_create_slot{ };   // CreateSession( settings )
		std::size_t match_framework_match_slot{ };    // MatchSession( settings )
		std::size_t match_framework_close_slot{ };    // CloseSession( )
		// IMatchEventsSubscription.
		std::size_t match_events_subscribe_slot{ };
		std::size_t match_events_unsubscribe_slot{ };
		// IMatchSession.
		std::size_t match_session_system_data_slot{ };  // GetSessionSystemData( )
		std::size_t match_session_settings_slot{ };     // GetSessionSettings( )
		std::size_t match_session_update_slot{ };       // UpdateSessionSettings( update )
		std::size_t match_session_command_slot{ };      // Command( command )
		// vstdlib's KeyValues symbol table, through the export that returns
		// it: GetSymbolForString( name, create ), GetStringForSymbol( symbol )
		// and GetSymbolForStringCaseSensitive( case_insensitive, name, create ).
		const char* key_values_system_export{ };
		std::size_t key_values_symbol_slot{ };
		std::size_t key_values_name_slot{ };
		std::size_t key_values_symbol_case_slot{ };
		// the game's Steam API library; the lobby uses its flat C exports for
		// invites and the friends list. null: no invites from the lobby.
		const char* steam_api_module{ };
		// the slots of a Steam callback object (CCallbackBase), which the
		// lobby builds to hear of invites: Run( data ), Run( data, io_failure,
		// call ) and GetCallbackSizeBytes( ). their order is the compiler's.
		std::size_t steam_callback_run_slot{ };
		std::size_t steam_callback_run_result_slot{ };
		std::size_t steam_callback_size_slot{ };

		// the client's own console (#276, docs/re/console.md).
		// IEngineVGui::ShowConsole( ): activates the GameUI (which pauses a
		// level) and then the console panel; showconsole and toggleconsole
		// run it. the client module's IGameConsole (its interface version)
		// and its Activate, Hide and IsConsoleVisible slots: the engine's
		// start-up -console path activates the panel directly.
		std::size_t engine_vgui_show_console_slot{ };
		const char* game_console_interface{ };
		std::size_t game_console_activate_slot{ };
		std::size_t game_console_hide_slot{ };
		std::size_t game_console_is_visible_slot{ };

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
	};

	// Portal 2's values for the running OS.
	const frontend_signatures_t& portal2_frontend_signatures( ) noexcept;

}
