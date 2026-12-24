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
		    "55 8B EC 83 EC 08 53 8B D9",
		    "55 89 E5 57 56 53 83 EC 1C 8B 4D 08",
		};
	};

}
