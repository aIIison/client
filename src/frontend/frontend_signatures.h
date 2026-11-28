#pragma once

#include <cstddef>

namespace p2sr::game {

	// everything frontend/ needs from the game: the front-end trims (task
	// 2.6). the values for the running OS are in frontend/signatures_windows.cpp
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
	};

	// Portal 2's values for the running OS.
	const frontend_signatures_t& portal2_frontend_signatures( ) noexcept;

}
