#pragma once

#include "feature_table.h"
#include "routes.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the viewsnaps feature's pure parts (docs/viewsnaps-plan.md): the player's mouse values kept while
// a snap is armed, which route is for where the player is, and the hints in the client's words.
namespace p2sr::viewsnaps {
	inline constexpr std::uint32_t max_divider{ 10000 };

	// the player's own mouse values, each the cvar's text as the engine keeps it ("0.76").
	struct own_mouse_t {
		std::string m_sensitivity;
		std::string m_yaw;
		std::string m_customaccel;
		std::string m_rawinput;
	};

	// them in one line, separated by spaces, for p2sr_viewsnap status.
	std::string mouse_text( const own_mouse_t& own );

	// the float the engine reads from a kept text, as it does: atof, then float.
	float kept_value( const std::string& text );

	// the shortest text the game reads back as the same float: 0.0001, not 0.000100000005.
	std::string value_text( double value );

	// srconfigs' category for where the player is (its "category" svar,
	// which cat_only and non_cat_only test): sp_cm, coop_cm, solocoop (a
	// Solo Co-op run), amc (other coop) or fullgame.
	const char* srconfigs_category( bool challenge_mode, bool coop, bool solo_coop ) noexcept;

	// the route for where the player is when the map has no pick: the
	// first that holds there. null for none.
	const snap_route_t* route_for( const std::vector< snap_route_t >& routes, const settings::here_t& here,
	                               const std::string& category );

	// whether a map load may arm a route's first step on its own: only in
	// challenge mode, whose attempt starts after the load (the rules allow
	// automatic changes at a load there and nowhere else).
	constexpr bool load_may_arm( bool challenge_mode ) noexcept {
		return challenge_mode;
	}

	// srconfigs' hint text in the client's words: its console aliases become
	// the binds a player presses ("viewsnap_next" is "Arm next snap").
	std::string player_hint( const std::string& hint );
}
