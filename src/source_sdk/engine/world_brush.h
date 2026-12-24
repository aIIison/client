#pragma once

#include "game_modules.h"
#include "global.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// the loaded map's worldbrushdata_t; only its count of func_occluders.
	struct worldbrushdata_t {
		std::uint8_t m_unknown_00[ 0x28 ];
		int          numoccluders;
	};

	static_assert( offsetof( worldbrushdata_t, numoccluders ) == 0x28, "worldbrushdata_t ABI changed" );

	// the engine's host_state.worldbrush: the loaded map, or null. RecomputeOccluderEdgeList reads it and then its
	// occluders, so the signature holds the offset above too (docs/re/fixes.md).
	inline Global< worldbrushdata_t* > host_state_worldbrush{
	    engine, "A1 [? ? ? ?] 8B 50 24 8B 58 2C 89 55 D8 8B 50 3C 8B 40 28 48",
	    on_linux(
	        "A1 [? ? ? ?] C7 87 CC 00 00 00 00 00 00 00 C7 87 FC 00 00 00 00 00 00 00 C7 87 E0 00 00 00 00 00 00 00 C7 "
	        "87 70 01 00 00 00 00 00 00 C7 87 84 01 00 00 00 00 00 00 C7 87 84 02 00 00 00 00 00 00 C7 87 98 02 00 00 "
	        "00 00 00 00 C7 87 AC 02 00 00 00 00 00 00 8B 58 24 8B 50 2C 89 5D ? 8B 58 3C 8B 40 28" ) };

}
