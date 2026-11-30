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
			return signatures;
		}

	}

	// Portal 2 on Windows.
	const frontend_signatures_t& portal2_frontend_signatures( ) noexcept {
		static const frontend_signatures_t signatures{ portal2_windows( ) };
		return signatures;
	}

}
