#pragma once

#include "client.h"
#include "hud/hud.h"
#include "hud/hud_editor.h"

#include <cstddef>
#include <cstdint>

namespace p2sr {

	// the HUD and its layout editor. the elements add themselves (hud/hud_element.h).
	struct HudPart {
		explicit HudPart( Client* client ) : m_client( client ) {
		}

		// -- the install steps, in the order Client runs them --

		void install_hud( );
		void install_editor( );
		void add_commands( );

		// -- the layout editor, from Settings, the pause menu or p2sr_hud_edit --

		// the screens that would cover the HUD close while it is open, and come back when it closes.
		bool open_hud_editor( );
		void edit_layout( std::int32_t );  // its row's button
		void close_covering_screens( );
		void hud_editor_closed( bool );

		Client* m_client{ };

		hud::Hud m_hud;

		// the layout editor, and which screens it closed and brings back.
		hud::HudEditor m_hud_editor;
		bool           m_reopen_menu{ };
		bool           m_reopen_pause{ };
		bool           m_reopen_settings{ };
	};

	// a callback that calls the HUD: hud_callback< &HudPart::open_hud_editor >.
	template < auto... path >
	inline constexpr auto hud_callback = member_callback< &Client::hud, path... >;

}
