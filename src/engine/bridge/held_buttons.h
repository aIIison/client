#pragma once

#include <cstddef>

// letting go of the player's held buttons once a demo stops playing: it runs the recording's "+moveleft" and
// "-moveleft", and left between the two the button stays down in the next map (docs/re/demo_playback.md). only
// the player's key buttons: other pairs act on the game's UI as they go up.
namespace p2sr {
	// the buttons let go of, by name without the '-'. Each one's "-name" in
	// client.dll releases the key state only (docs/re/demo_playback.md).
	// clang-format off
	inline constexpr const char* held_buttons[]{
	    "alt1",    "alt2",     "attack",   "attack2",   "back",   "break",   "coop_ping",   "duck",
	    "forward", "grenade1", "grenade2", "jlook",     "jump",   "klook",   "left",        "lookdown",
	    "lookup",  "movedown", "moveleft", "moveright", "moveup", "reload",  "remote_view", "right",
	    "speed",   "strafe",   "use",      "walk",      "zoom",   "zoom_in", "zoom_out",
	};
	// clang-format on

	inline constexpr std::size_t held_button_count{ sizeof( held_buttons ) / sizeof( held_buttons[ 0 ] ) };
}
