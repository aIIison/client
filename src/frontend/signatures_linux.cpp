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

			// the coop lobby has no Linux values yet (#219): matchmaking.so,
			// libsteam_api.so and GCC's slot order aren't checked, so the
			// row stays unavailable and the stock coop lobby stays
			// (docs/re/coop_lobby.md).

			// the console's takeover has no Linux values yet (#287): GCC's
			// destructor pair may move the slots, and engine.so and client.so
			// aren't checked. the console key still opens the client's
			// console; only a scripted showconsole or -console shows the
			// game's panel (docs/re/console.md).
			return signatures;
		}

	}

	// Portal 2 on Linux.
	const frontend_signatures_t& portal2_frontend_signatures( ) noexcept {
		static const frontend_signatures_t signatures{ portal2_linux( ) };
		return signatures;
	}

}
