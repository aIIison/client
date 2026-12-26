#pragma once

#include "interface.h"
#include "one_system_only.h"
#include "virtual.h"

namespace p2sr::sdk {

	// VGUI_Surface031 (vguimatsurface): what the game's own menus draw on, and their cursor (docs/re/frontend.md,
	// "The menu cursor").
	class ISurface final : public Interface {
	public:
		static constexpr const char* version{ "VGUI_Surface031" };

		union {
			// whether one of the game's menus wants the cursor.
			Virtual< bool( ), linux_only, 56 > IsCursorVisible;
		};
	};
	static_assert( sizeof( ISurface ) == 1, "nothing may stand before a Virtual" );

}
