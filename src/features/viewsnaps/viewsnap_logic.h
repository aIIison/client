#pragma once

#include "feature_table.h"
#include "routes.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the viewsnaps feature's pure parts (docs/viewsnaps-plan.md): the player's
// mouse values kept while a snap is armed (and across a crash), which route is for where the player is, when a
// load may arm, and the hints in the client's words. Portable and UI-free;
// used when the player arms, resets or changes a row, never per frame.
namespace p2sr::viewsnaps {
	inline constexpr std::uint32_t max_divider{ 10000 };

	// the player's own mouse values, put back by Reset mouse (and at the
	// next start after a crash while armed): each the cvar's text as the
	// engine keeps it ("0.76"), set back verbatim, never through a float.
	struct saved_mouse_t {
		std::string m_sensitivity;
		std::string m_yaw;
		std::string m_customaccel;
		std::string m_rawinput;  // empty: not kept (a config from before it was)
	};

	// text that is one finite number and nothing else (no spaces, no
	// second command), as the saved values must be to go to the console.
	bool number_text( const char* text );

	// a cvar's text to keep: the engine's own when it is a number, else the
	// shortest text that gives the same float back.
	std::string kept_text( const char* text, double value );

	// the float the engine reads from a kept text, as it does: atof, then float.
	float kept_value( const std::string& text );

	// as the config keeps them: "<sensitivity> <m_yaw> <m_customaccel>
	// <m_rawinput>", each text verbatim. parse is false for text that isn't
	// three or four numbers with a positive sensitivity (empty: nothing saved).
	std::string saved_text( const saved_mouse_t& saved );
	bool        parse_saved( const char* text, saved_mouse_t& out );

	// "<cvar> <value>" for the console, the value with 9 significant digits.
	std::string value_command( const char* cvar, double value );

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
