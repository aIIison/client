#pragma once

#include "function.h"
#include "game_modules.h"
#include "on_linux.h"

namespace p2sr::sdk {

	// every module calls it at each step of its start-up (docs/re/boot.md). tier0 exports it under this name, and only
	// logs with -profile.
	inline Function< Free< void( const char* format, ... ) > > COM_TimestampedLog{
	    tier0, "55 8B EC 81 EC ? ? 00 00 | 0F B6 05", on_linux( "56 53 81 EC ? ? 00 00 | 80 3D ? ? ? ? 00 0F B6 05" ) };

}
