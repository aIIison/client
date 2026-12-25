#pragma once

#include <cstdint>
#include <string>

// a restart's cover window: from the game a restart replaces to the boot screen of the one it starts, p2sr shows the
// old game's last frame at its place, its bar easing on. the old game names it, the boot step opens it before it waits
// for the old game to exit, and the new game's core takes over its bar and closes it.
namespace p2sr::os {
	// the old game, as it starts the boot step again: puts what the cover needs in
	// the environment. picture is a top-down 32-bit BMP of the game's client area
	// as drawn, before Brightness and Intensity, percent the bar in it.
	void name_restart_cover( const std::string& picture, float percent );

	// the old game: right after the new process started; lets it take the
	// foreground when this game has it.
	void allow_restart_cover( std::uint32_t process );

	// the old game: whether the process's cover window is on screen yet.
	bool restart_cover_shown( std::uint32_t process );

	// the boot step: opens the cover the old game named, if any, on a thread of its own (on Linux a process), and
	// returns once it shows (or couldn't). the picture is deleted once read. false when there was none or it couldn't
	// open.
	bool open_restart_cover( );

	// the new game's core: the cover's bar in percent, which stops moving
	// from then on; negative when this process has no cover.
	float restart_cover_percent( );

	// the new game's core: closes the cover; nothing when there is none.
	void close_restart_cover( );
}
