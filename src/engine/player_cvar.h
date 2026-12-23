#pragma once

#include <string>
#include <vector>

namespace p2sr {
	// the player's own value of a cvar the client holds at another one for a while: what the game's config gets
	// (bridge/game_config.h).
	struct player_cvar_t {
		std::string m_name;
		std::string m_text;
	};

	using player_cvars_t = std::vector< player_cvar_t >;
}
