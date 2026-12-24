#pragma once

#include "function.h"
#include "game_modules.h"

namespace p2sr::sdk {

	class CBaseEntity;

	// challenge mode's end flags, the entity challenge_mode_end_node (docs/re/engine_events.md). the class's name is
	// ours.
	class CChallengeModeEndNode {
	public:
		// something touches them. 1 is the offset of the byte that makes them the joke ending, which completes nothing.
		static inline Function< void( CChallengeModeEndNode* node, CBaseEntity* other ) > Touch{
		    server,
		    "55 8B EC 83 EC 0C 56 57 8B 7D 08 8B 07 8B 90 54 01 00 00 8B F1 8B CF FF D2 84 C0 0F 84 ? ? ? ? 80 BE [1: "
		    "? ? ? ?] 00",
		    on_linux( "56 53 83 EC 50 8B 74 24 60 8B 5C 24 5C 8B 06 56 FF 90 58 01 00 00 83 C4 10 84 C0 0F 84 ? ? ? ? "
		              "80 BB [1: ? ? ? ?] 00" ) };
	};

}
