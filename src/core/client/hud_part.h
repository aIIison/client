#pragma once

#include "client.h"
#include "fullgame/fullgame_hud.h"
#include "hud/crosshair.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"
#include "viewsnaps/viewsnap_hud.h"

#include <cstdint>

namespace p2sr {

	// the HUD, its elements and layout editor, and the custom crosshair.
	struct HudPart {
		explicit HudPart( Client* client ) : m_client( client ) {
		}

		// the install steps, in the order Client runs them.
		void install_hud( );
		void install_editor( );
		void install_crosshair( );
		void add_commands( );

		// the stock crosshair as the custom one leaves it: its dots and brackets
		// hidden under the custom ones, its size row in 1080p pixels with Scale
		// with resolution.
		void update_stock_crosshair( );

		// the HUD layout editor, from Settings, the pause menu or p2sr_hud_edit.
		// the screens that would cover the HUD close while it is open and come
		// back when it closes.
		bool open_hud_editor( );

		Client* m_client{ };

		hud::Hud               m_hud;
		fullgame::FullgameHud  m_fullgame_hud;
		viewsnaps::ViewsnapHud m_viewsnap_hud;

		// the HUD layout editor, and which screens (bits in open_hud_editor's
		// order) it closed and brings back.
		hud::HudEditor m_hud_editor;
		std::uint32_t  m_hud_editor_return{ };

		// the custom crosshair and portal indicator, drawn on the screen through
		// the engine bridge in place of the stock parts fixes/ hides; their
		// options and preview are in Settings.
		crosshair::Crosshair m_crosshair;
	};

}
