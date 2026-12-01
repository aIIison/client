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
			// system's interface does. not yet checked against inputsystem.so
			// (#179).
			signatures.input_stack_interface               = "InputStackSystemVersion001";
			signatures.input_stack_push_slot               = 8;
			signatures.input_stack_enable_slot             = 10;
			signatures.input_stack_set_cursor_visible_slot = 11;
			signatures.input_stack_set_mouse_capture_slot  = 13;

			// the pause menu's takeover isn't found in client.so yet (#160):
			// without it the stock pause menu stays (docs/re/frontend.md).
			signatures.engine_vgui_is_game_ui_visible_slot = 3;
			// one later than on Windows, as GetPanel is. not yet checked
			// against engine.so (#187).
			signatures.engine_vgui_load_started_slot    = 22;
			signatures.engine_vgui_load_finished_slot   = 23;
			signatures.engine_vgui_update_progress_slot = 27;

			// the coop lobby has no Linux values yet (#219): matchmaking.so,
			// libsteam_api.so and GCC's slot order aren't checked, so the
			// row stays unavailable and the stock coop lobby stays
			// (docs/re/coop_lobby.md).

			// the console's takeover (#287, docs/re/console.md): one slot later
			// than on Windows in both interfaces, after GCC's destructor pair.
			signatures.engine_vgui_show_console_slot = 17;
			signatures.game_console_interface        = "GameConsole004";
			signatures.game_console_activate_slot    = 2;
			signatures.game_console_hide_slot        = 4;
			signatures.game_console_is_visible_slot  = 6;
			return signatures;
		}

	}

	// Portal 2 on Linux.
	const frontend_signatures_t& portal2_frontend_signatures( ) noexcept {
		static const frontend_signatures_t signatures{ portal2_linux( ) };
		return signatures;
	}

}
