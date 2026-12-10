#pragma once

#include <cstddef>

// the rules' command list (docs/verification.md, R-cmd): the limits of the
// game's own console variables that the run badge reads (#978). written by
// hand from p2sr/rules' commands.csv at commit 3cb8816; the list's SAR
// commands aren't the game's, and its "Non-NaN" values (sensitivity,
// cl_yawspeed, cl_pitchspeed) name no range, so neither is here. nor is
// rate: the list gives 10000, the game's default, but the game itself sets
// it to 30000 as it starts, so every setup would read as outside.
namespace p2sr::run_mode {
	struct rule_t {
		const char* m_name;
		float       m_min;
		float       m_max;
		bool        m_whole;  // only whole numbers: the list gives "0, 1"
	};

	inline constexpr rule_t rules[]{
	    { "fps_max", 30.0f, 999.0f, false },
	    { "cl_fov", 45.0f, 140.0f, false },
	    { "cl_forwardspeed", 0.0f, 175.0f, false },
	    { "cl_backspeed", 0.0f, 175.0f, false },
	    { "cl_sidespeed", 0.0f, 175.0f, false },
	    { "cl_mouselook", 0.0f, 1.0f, true },
	    { "cl_showpos", 0.0f, 1.0f, true },
	    { "developer", 0.0f, 1.0f, true },
	    { "mat_fullbright", 0.0f, 1.0f, true },
	    // banned: the list gives the one value they keep, or none, which
	    // leaves them off.
	    { "cl_interp", 0.1f, 0.1f, false },
	    { "cl_interp_ratio", 2.0f, 2.0f, false },
	    { "vm_debug", 0.0f, 0.0f, true },
	    { "net_fakelag", 0.0f, 0.0f, false },
	    { "net_fakejitter", 0.0f, 0.0f, false },
	    { "net_fakeloss", 0.0f, 0.0f, false },
	};
	inline constexpr std::size_t rule_count = sizeof( rules ) / sizeof( rules[ 0 ] );
	static_assert( rule_count <= 32, "the badge keeps one bit per rule" );
}
