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
		    server, "55 8B EC 51 A1 ? ? ? ? | 53 BB 01 00 00 00 89 4D FC 39 58 14 0F 8C",
		    on_linux( "55 57 56 53 83 EC 1C | A1 ? ? ? ? 8B 48 14 85 C9 0F 8E ? ? ? ? BD 01 00 00 00" ) };
	};

}
