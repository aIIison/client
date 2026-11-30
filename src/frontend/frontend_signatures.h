#pragma once

#include <cstddef>

namespace p2sr::game {

	// everything frontend/ needs from the game: the front-end trims (task
	// 2.6), the menu cursor (#177), the pause menu's takeover (task 3.14) and
	// the load hooks (#172). the values for the running OS are in
	// frontend/signatures_windows.cpp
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

		// IEngineVGui's loading screen methods (VEngineVGui001), which the
		// engine calls on the main thread for every load:
		// OnLevelLoadingStarted( const char* level, bool local_server ) from
		// the start of the loading plaque, OnLevelLoadingFinished( ) from its
		// end, and UpdateProgressBar( int stage ) as the load moves on.
		std::size_t engine_vgui_load_started_slot{ };
		std::size_t engine_vgui_load_finished_slot{ };
		std::size_t engine_vgui_update_progress_slot{ };
	};

	// Portal 2's values for the running OS.
	const frontend_signatures_t& portal2_frontend_signatures( ) noexcept;

}
