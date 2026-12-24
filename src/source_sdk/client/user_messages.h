#pragma once

#include "function.h"
#include "game_modules.h"
#include "on_linux.h"

// the client's handlers of what the server tells it.
namespace p2sr::sdk {

	struct bf_read;

	// a challenge mode run ended that had cheats on: it opens the stock dialog about that. the message carries nothing
	// (docs/re/frontend.md, "Challenge mode popups").
	inline Function< Free< void( bf_read* message ) > > MsgFunc_ChallengeModeCheatSession{
	    client,
	    "55 8B EC 83 EC 38 | 56 E8 ? ? ? ? 8B C8 E8 ? ? ? ? 6A 00 8D 45 FC 6A 01 50 C7 45 FC 3B 00 00 00 C7 45 F8 0C "
	    "00 00 00",
	    on_linux( "56 53 83 EC 44 | E8 ? ? ? ? 83 EC 0C 50 E8 ? ? ? ? 83 C4 10 E8 ? ? ? ? 89 C3 E8 ? ? ? ? C7 44 24 0C "
	              "3B 00 00 00 83 EC 08 8D 54 24 14 52 50 E8 ? ? ? ? C7 44 24 20 0C 00 00 00" ) };

}
