#pragma once

#include "game_state.h"

#include <cstdint>

// after a modpack change applied in a map, the level loads again so every
// change shows (#503): a changed collision file, a sound already played or
// any other file the game read at the map's load only shows after it.
// once per apply, never in the menu.
namespace p2sr::modpacks {
	enum class level_reload_t : std::uint8_t {
		none,     // no map (the menu or a load), or a demo plays: nothing to reload
		chamber,  // a challenge mode chamber: the Restart key's path, so a run's attempt ends as a reset
		level,    // single player: the map starts again from its start
		coop,     // a coop host: the map starts again for both players
		guest,    // a coop guest: only the host can restart the map
	};

	constexpr level_reload_t level_reload( const game_state_t& state ) noexcept {
		if( !state.m_map[ 0 ] || state.m_loading || state.m_demo_playback )
			return level_reload_t::none;
		if( state.m_coop_role == coop_role_t::guest )
			return level_reload_t::guest;
		if( state.m_challenge_mode )
			return level_reload_t::chamber;
		return state.m_coop_role == coop_role_t::host ? level_reload_t::coop : level_reload_t::level;
	}

	// the console line for a reload outside challenge mode, the one the
	// game's own Restart sends (docs/re/restart.md): restart_level, or
	// mp_restart_level for a coop host. null for the others: a chamber
	// restarts through the Restart key (restart::Restart::request).
	constexpr const char* level_reload_command( level_reload_t reload ) noexcept {
		switch( reload ) {
		case level_reload_t::level:
			return "restart_level";
		case level_reload_t::coop:
			return "mp_restart_level";
		default:
			return nullptr;
		}
	}
}
