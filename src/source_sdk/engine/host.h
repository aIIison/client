#pragma once

#include "function.h"
#include "game_modules.h"
#include "signature.h"

namespace p2sr::sdk {

	// writes a config file under cfg/: a splitscreen player's, or with -1 the one of the whole game (docs/re/loads.md,
	// "The config writer").
	inline Function< Free< void( int player, const char* file ) > > Host_WriteConfiguration{
	    engine,
	    "55 8B EC 81 EC 4C 01 00 00 | 56 8B 75",
	    "55 BA ? ? ? ? 89 E5 | 57 56 53 81 EC 6C",
	};

	// Host_AccumulateTime where it holds the frame time between 1 ms and 100 ms (docs/re/frametime.md). [1: ] is the
	// start of its load of the 1 ms. how far on it stores the frame time shows in the bytes after that, and on Linux in
	// the jump in front of it.
	inline constexpr Signature frametime_clamp{
	    engine,
	    "[1: DD 05] ? ? ? ? D9 C9 DB F1 76 04 DD D9 EB 02 DD D8 D9 15",
	    "66 0F 2F 0D ? ? ? ? 77 08 [1: F3 0F]",
	};

	// how far it is from the end of [1: ] to that store.
	constexpr std::uint8_t frametime_store_distance( ) noexcept {
		return os::linux_build ? 6 : 16;
	}

}
