#pragma once

#include "function.h"
#include "game_modules.h"

namespace p2sr::sdk {

	// writes a config file under cfg/: a splitscreen player's, or with -1 the one of the whole game (docs/re/loads.md,
	// "The config writer").
	inline Function< Free< void( int player, const char* file ) > > Host_WriteConfiguration{
	    engine, "55 8B EC 81 EC 4C 01 00 00 | 56 8B 75 0C 85 F6 75 05 BE",
	    on_linux( "55 BA ? ? ? ? 89 E5 | 57 56 53 81 EC 6C 01 00 00 8B 5D 0C 8B 45 08 85 DB 0F 44 DA 80 3D" ) };

}
