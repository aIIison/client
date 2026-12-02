#pragma once

#include <cstddef>

// letting go of the player's held buttons once a demo stops playing (#334).
// A demo keeps the console commands its recording ran, key binds' "+moveleft"
// and "-moveleft" among them, and runs them again as it plays; leaving it
// between the two left the button down in the next map
// (docs/re/demo_playback.md). "-moveleft" with no key number lets go of the
// button whichever keys hold it.
//
// Only the player's key buttons are let go of: their '-' command does nothing
// but release the key state. Other '+'/'-' pairs act on the game's UI as they
// go up ("-leaderboard" hides the GameUI and closes all its windows,
// "-showscores" the scoreboard, "-mouse_menu" the gesture menu), and running
// them while a demo's map closes broke the game (#529).
namespace p2sr {
	// the buttons let go of, by name without the '-'. Each one's "-name" in
	// client.dll releases the key state only (docs/re/demo_playback.md).
	inline constexpr const char* held_buttons[]{
	    "alt1",
	    "alt2",
	    "attack",
	    "attack2",
	    "back",
	    "break",
	    "coop_ping",
	    "duck",
	    "forward",
	    "grenade1",
	    "grenade2",
	    "jlook",
	    "jump",
	    "klook",
	    "left",
	    "lookdown",
	    "lookup",
	    "movedown",
	    "moveleft",
	    "moveright",
	    "moveup",
	    "reload",
	    "remote_view",
	    "right",
	    "speed",
	    "strafe",
	    "use",
	    "walk",
	    "zoom",
	    "zoom_in",
	    "zoom_out",
	};

	inline constexpr std::size_t held_button_count{ sizeof( held_buttons ) / sizeof( held_buttons[ 0 ] ) };
}
