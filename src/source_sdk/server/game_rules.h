#pragma once

#include "function.h"
#include "game_modules.h"

namespace p2sr::sdk {

	// coop's rules.
	class CPortalMPGameRules {
	public:
		// both players are in: their statistics start from nothing, and the robots come out (docs/re/coop.md, "The
		// run's start"). the name is ours.
		static inline Function< void( CPortalMPGameRules* rules ) > StartRun{
		    server,
		    "55 8B EC 51 A1 ? ? ? ? | 53 BB 01 00 00 00 89 4D",
		    "55 57 56 53 83 EC 1C | A1 ? ? ? ? 8B 48",
		};

		// whether a player has finished a course's map. 1 is where the list of them is in the rules
		// (docs/re/coop_campaign.md): a byte for each, [2 players][6 courses][16 maps]. 2 is the server's pointer to the
		// rules, null without a level.
		static constexpr Signature IsPlayerLevelComplete{
		    server,
		    "55 8B EC 8B 0D [2: ? ? ? ?] 85 C9 75 04 32 C0 5D C3 8B 45 08 8B 55 0C 8D 04 40 8D 04 42 C1 E0 04 03 C1 8B 4D 10 8A "
		    "84 08 [1: ? ? ? ?] 5D C3",
		    "A1 [2: ? ? ? ?] 8B 54 24 04 85 C0 74 23 8D 0C 52 8B 54 24 08 8D 14 4A C1 E2 04 01 D0 8B 54 24 0C 0F B6 84 02 "
		    "[1: ? ? ? ?] C3",
		};
	};

}
