#pragma once

#include "function.h"
#include "game_modules.h"

#include <cstdint>

// states of the game that outlast a level, each with a counter (docs/re/coop.md, "Coop dialogue flags").
namespace p2sr::sdk {

	// a state's index, or -1.
	inline Function< Free< std::int32_t( const char* name ) > > GlobalEntity_GetIndex{
	    server, "55 8B EC 51 8B 45 08 50", "53 83 EC 18 8D 44 24 0E" };

	// GCC has the same body two functions before it, and only the next function's first byte tells the two apart.
	inline Function< Free< void( std::int32_t index, std::int32_t counter ) > > GlobalEntity_SetCounter{
	    server,
	    "55 8B EC 80 3D ? ? ? ? 00 75 1F 8B 45 08 85 C0 78 18 3B 05 ? ? ? ? 7D 10 8B 4D 0C 8B 15 ? ? ? ? 8D 04 40 89 "
	    "4C 82 08",
	    "80 3D ? ? ? ? 01 8B 44 24 04 74 ? 85 C0 78 ? 3B 05 ? ? ? ? 7D ? 8B 15 ? ? ? ? 8D 04 40 8D 04 82 8B 54 24 08 "
	    "89 50 08 C3 8D 76 00 8B" };

}
