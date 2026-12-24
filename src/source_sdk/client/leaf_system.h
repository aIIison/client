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
		    ExtractOccludedRenderables{ client, "55 8B EC 83 EC 08 F6 05",
		                                on_linux( "55 89 E5 57 56 53 83 EC 1C 0F B6 05 ? ? ? ? 84 C0 0F 84 ? ? ? ? A1 "
		                                          "? ? ? ? 8B 7D 0C 8B 40 30 85 C0 0F 84" ) };

		// the only call of ExtractOccludedRenderables, inside BuildRenderablesList: [1: ].
		static constexpr Signature extract_occluded_call{
		    client, "FC 52 56 50 8B CF [1: E8 ? ? ? ?]",
		    on_linux( "8B BD ? ? ? ? 57 56 50 53 [1: E8 ? ? ? ?] 83 C4 0C FF B5 ? ? ? ? FF 75 ? 57 56 50" ) };
	};

}
