#pragma once

#include "function.h"
#include "game_modules.h"
#include "signature.h"

namespace p2sr::sdk {

	// writes a config file under cfg/: a splitscreen player's, or with -1 the one of the whole game (docs/re/loads.md,
	// "The config writer").
	inline Function< Free< void( int player, const char* file ) > > Host_WriteConfiguration{
	    engine, "55 8B EC 81 EC 4C 01 00 00 | 56 8B 75",
	    on_linux( "55 BA ? ? ? ? 89 E5 | 57 56 53 81 EC 6C 01 00 00 8B 5D 0C 8B 45 08 85 DB 0F 44 DA 80 3D" ) };

	// Host_AccumulateTime where it holds the frame time between 1 ms and 100 ms (docs/re/frametime.md). [1: ] is the
	// start of its load of the 1 ms, and [2: ] is around the address of that double.
	inline constexpr Signature frametime_clamp{
	    engine, "02 DD D9 [1: DD 05] [2: ? ? ? ?]",
	    on_linux( "F3 0F 10 0D ? ? ? ? F3 0F 11 05 ? ? ? ? 0F 2F C8 0F 86 ? ? ? ? 66 0F EF C9 F3 0F 5A C8 66 0F 2F 0D "
	              "[2: ? ? ? ?] 77 08 [1: F3 0F] 10 05 ? ? ? ? F3 0F 11 05 ? ? ? ? E9" ) };

}
