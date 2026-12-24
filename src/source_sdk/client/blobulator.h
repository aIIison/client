#pragma once

#include "game_modules.h"
#include "signature.h"

namespace p2sr::sdk {

	// where the client's first blob renderer, for gel in the air, makes the thread pool they all use: [1: ] is the
	// client's pointer to it, [2: ] how many of them use it (docs/re/savestates.md). the name is ours.
	inline constexpr Signature blob_pool_made{
	    client,
	    "83 3D [2: ? ? ? ?] 00 75 ? FF 15 ? ? ? ? 8A 4D F8 80 E1 F8 A3 [1: ? ? ? ?] 88 4D F8 F6 C1 02 74 ? B9 40 00 00 "
	    "00 33 F6 8D BD ? ? ? ? F3 A5 BE 01 00 00 00 C7 85 ? ? ? ? 03 00 00 00 C7 85 ? ? ? ? 00 00 00 00 C7 85 ? ? ? ? "
	    "00 80 00 00 89 B5 ? ? ? ? 8B 10 8B 52 0C 68",
	    on_linux( "A3 [1: ? ? ? ?] 83 EC 04 C7 85 ? ? ? ? 03 00 00 00 8D 8D ? ? ? ? C7 85 ? ? ? ? 01 00 00 00 C7 85 ? "
	              "? ? ? 00 80 00 00 C7 85 ? ? ? ? 00 00 00 00 C6 45 ? 00 8B 10 68 ? ? ? ? 51 50 FF 52 5C A1 [2: ? ? ? "
	              "?] 83 C4 10 E9" ) };

}
