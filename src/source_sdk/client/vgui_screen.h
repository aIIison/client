#pragma once

#include "function.h"
#include "game_modules.h"

namespace p2sr::sdk {

	class IClientRenderable;

	// a screen in the level with a panel painted on it.
	class C_VGuiScreen {
	public:
		// IClientRenderable::DrawModel for a screen, which paints the whole panel. on Linux this is the thunk in that
		// interface's table, and the next function's start makes it unique (docs/re/fixes.md).
		static inline Function< int( IClientRenderable* renderable, int flags, const void* instance ) > DrawModel{
		    client,
		    "55 8B EC 51 53 56 8B F1 8D 8E ? ? 00 00 E8 ? ? ? ? 8B D8 85 DB 75 0A 5E 33 C0 5B 8B E5 5D C2 08 00 8A 8E "
		    "? ? 00 00 8B 03 8B 40 6C",
		    on_linux( "83 6C 24 04 04 E9 ? ? ? ? 8D B6 00 00 00 00 8B 44 24 04 8B 0D ? ? ? ? 8B 80 FC 0A 00 00" ) };
	};

}
