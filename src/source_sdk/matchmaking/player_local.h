#pragma once

#include "function.h"
#include "game_modules.h"

namespace p2sr::sdk {

	struct KeyValues;

	// matchmaking's own IPlayerLocal.
	class PlayerLocal {
	public:
		// uploads a finish to the game's Steam leaderboards. it logs "PlayerLocal::UpdateLeaderboardData for %s ..."
		// (docs/re/frontend.md).
		static inline Function< void( PlayerLocal* player, KeyValues* finish ) > UpdateLeaderboardData{
		    matchmaking,
		    "55 8B EC 83 EC 08 53 8B D9 8B 03 8B 50 08 89 5D F8 FF D2 50 68 ? ? ? ? FF 15 ? ? ? ? 8B 4D 08 83 C4 08 E8",
		    on_linux( "55 89 E5 57 56 53 83 EC 1C 8B 4D 08 8B 5D 0C 8B 01 89 4D DC 8B 40 08 3D ? ? ? ? 0F 85 ? ? ? ? "
		              "8D 41 14 83 EC 08 50 68 ? ? ? ? E8 ? ? ? ? 89 1C 24 E8" ) };
	};

}
