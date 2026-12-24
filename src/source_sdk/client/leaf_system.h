#pragma once

#include "function.h"
#include "game_modules.h"

namespace p2sr::sdk {

	// which leaves of the level the client's models are in.
	class CClientLeafSystem {
	public:
		// takes the models that the level's occluders hide out of a view's list, and returns how many are left
		// (docs/re/fixes.md).
		static inline Function< int( CClientLeafSystem* leaf_system, int count, void* renderables, void* infos ) >
		    ExtractOccludedRenderables{ client,
		                                "55 8B EC 83 EC 08 F6 05 ? ? ? ? 01 75 16 83 0D ? ? ? ? 01 68 ? ? ? ? B9 ? ? ? "
		                                "? E8 ? ? ? ? 8B 0D ? ? ? ? 33 C0 39 41 30 75 09 8B 45 08 8B E5 5D C2 0C 00",
		                                on_linux( "55 89 E5 57 56 53 83 EC 1C 0F B6 05 ? ? ? ? 84 C0 0F 84 ? ? ? ? A1 "
		                                          "? ? ? ? 8B 7D 0C 8B 40 30 85 C0 0F 84" ) };
	};

}
