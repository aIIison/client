#pragma once

// how big a Portal 2 player is, in units, measured from the feet, and how fast one can go. the names are ours.
namespace p2sr {
	// -- the hull --

	inline constexpr float player_width{ 32.0f };
	inline constexpr float hull_half{ player_width / 2.0f };

	// standing and crouched.
	inline constexpr float player_height{ 72.0f };
	inline constexpr float ducked_height{ 36.0f };

	// -- the eye and the middle --

	inline constexpr float eye_height{ 64.0f };
	inline constexpr float ducked_eye_height{ 28.0f };

	// a standing player's.
	inline constexpr float middle_height{ 36.0f };

	// -- speed --

	// how fast a player walks: the default of cl_forwardspeed, cl_backspeed and cl_sidespeed.
	inline constexpr float walk_speed{ 175.0f };

	// faster than the game lets a player move (sv_maxvelocity on each axis): a portal, not a speed.
	inline constexpr float fastest_player{ 6100.0f };
}
