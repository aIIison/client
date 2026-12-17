#pragma once

#include "feature_table.h"
#include "routes.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the viewsnaps feature's pure parts (docs/viewsnaps-plan.md): the player's
// mouse values kept while a snap is armed (and across a crash), the auto
// count divider's choice, which route is for where the player is, when a
// load may arm, and the hints in the client's words. Portable and UI-free;
// used when the player arms, resets or changes a row, never per frame.
namespace p2sr::viewsnaps {
	// the most a compensated sensitivity goes to: the auto count divider
	// picks a smaller divider before the sensitivity would pass it.
	inline constexpr float         max_auto_sensitivity{ 1000.0f };
	inline constexpr std::uint32_t max_divider{ 10000 };

	// the player's own mouse values, put back by Reset mouse (and at the
	// next start after a crash while armed).
	struct saved_mouse_t {
		float        m_sensitivity{ };
		float        m_yaw{ };
		std::int32_t m_customaccel{ };
	};

	// the auto count divider's state: the player's own sensitivity and the
	// standing divider it was compensated for.
	struct auto_divider_t {
		float         m_sensitivity{ };
		std::uint32_t m_divider{ 1 };
	};

	// as the config keeps them: "<sensitivity> <m_yaw> <m_customaccel>" and
	// "<sensitivity> <divider>", the numbers with 9 significant digits so a
	// float comes back exactly. parse is false for text that isn't one
	// (empty: nothing saved).
	std::string saved_text( const saved_mouse_t& saved );
	bool        parse_saved( const char* text, saved_mouse_t& out );
	std::string auto_text( const auto_divider_t& state );
	bool        parse_auto( const char* text, auto_divider_t& out );

	// "<cvar> <value>" for the console, the value with 9 significant digits.
	std::string value_command( const char* cvar, double value );

	// the standing divider for a player's own sensitivity: the Count divider
	// row's, made smaller only as far as the compensated sensitivity
	// (sensitivity * divider) must stay at or under max_auto_sensitivity.
	// 1 for a sensitivity that isn't finite and positive.
	std::uint32_t auto_divider( float sensitivity, std::uint32_t row ) noexcept;

	// srconfigs' category for where the player is (its "category" svar,
	// which cat_only and non_cat_only test): sp_cm, coop_cm, solocoop (a
	// Solo Co-op run), amc (other coop) or fullgame.
	const char* srconfigs_category( bool challenge_mode, bool coop, bool solo_coop ) noexcept;

	// the route for where the player is: the first that holds there and,
	// when it belongs to a choice, is the variant the player picked
	// (pick( choice ) gives the picked value). null for none.
	using pick_fn_t = const char* (*)( void* context, const std::string& choice );
	const snap_route_t* route_for( const std::vector< snap_route_t >& routes, const settings::here_t& here, const std::string& category, pick_fn_t pick,
	                               void* context );

	// whether a map load may arm a route's first step on its own: in
	// Practice mode, and in challenge mode, whose attempt starts after the
	// load; never in a fullgame run (the rules let automation change
	// functional values only there).
	constexpr bool load_may_arm( run_mode_t mode, bool challenge_mode ) noexcept {
		return mode == run_mode_t::practice || challenge_mode;
	}

	// srconfigs' hint text in the client's words: its console aliases become
	// the binds a player presses ("viewsnap_next" is "Arm next snap").
	std::string player_hint( const std::string& hint );

	// "Snap 2 of 3".
	std::string step_label( std::size_t step, std::size_t count );
}
