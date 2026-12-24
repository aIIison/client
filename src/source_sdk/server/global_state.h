#pragma once

#include "function.h"
#include "game_modules.h"

#include <cstdint>

// states of the game that outlast a level, each with a counter (docs/re/coop.md, "Coop dialogue flags").
namespace p2sr::sdk {

	// a state's index, or -1.
	inline Function< Free< std::int32_t( const char* name ) > > GlobalEntity_GetIndex{
	    server,
	    "55 8B EC 51 8B 45 08 50 8D 4D FC 51 B9 ? ? ? ? E8 ? ? ? ? 66 8B 55 FC B8 FF FF 00 00 66 3B D0 74 27 A1 ? ? ? "
	    "? 48 78 1F 56 8B 35",
	    on_linux( "53 83 EC 18 8D 44 24 0E 83 EC 04 FF 74 24 24 68 ? ? ? ? 50 E8 ? ? ? ? 0F B7 4C 24 1A 83 C4 0C 66 83 "
	              "F9 FF 74 ? 8B 15 ? ? ? ? 89 D0 83 E8 01 78" ) };

	// GCC has the same body right before it, and only the next function's first bytes tell the two apart.
	inline Function< Free< void( std::int32_t index, std::int32_t counter ) > > GlobalEntity_SetCounter{
	    server,
	    "55 8B EC 80 3D ? ? ? ? 00 75 1F 8B 45 08 85 C0 78 18 3B 05 ? ? ? ? 7D 10 8B 4D 0C 8B 15 ? ? ? ? 8D 04 40 89 "
	    "4C 82 08 5D C3",
	    on_linux(
	        "80 3D ? ? ? ? 01 8B 44 24 04 74 ? 85 C0 78 ? 3B 05 ? ? ? ? 7D ? 8B 15 ? ? ? ? 8D 04 40 8D 04 82 8B 54 "
	        "24 08 89 50 08 C3 8D 76 00 8B 44 24 04 85 C0 78" ) };

}
