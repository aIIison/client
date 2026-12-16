#pragma once

#include <cstdint>
#include <string>

// a restart's cover window (#1226): between the game a restart replaces and
// the one it starts, p2sr.exe shows the old game's last frame (its switching
// screen, saved as a picture) at the old game's place, its bar easing on,
// until the new game's boot screen is on screen. the old game names its
// window and the picture when it starts the boot step again
// (relaunch_after_exit); the boot step opens the cover before it waits for
// the old game to exit; the new game's core, in the same process, takes the
// cover's bar and closes it. the cover takes the foreground only when the
// old game had it. not part of os.h; restart_cover_windows.cpp and
// restart_cover_linux.cpp (no restart on Linux yet, #1200: no cover).
namespace p2sr::os {
	// the old game, as it starts the boot step again: what the new process's
	// cover needs, in its environment. picture: a top-down 32-bit BMP of the
	// game's client area as last presented; percent: the bar in it.
	void name_restart_cover( const std::string& picture, float percent );

	// the old game: right after the new process started; lets it take the
	// foreground when this game has it.
	void allow_restart_cover( std::uint32_t process );

	// the old game: whether the process's cover window is on screen yet.
	bool restart_cover_shown( std::uint32_t process );

	// the boot step: opens the cover the old game named, if any, on a thread
	// of its own, and returns once it shows (or couldn't). the picture is
	// deleted once read. false when there was none or it couldn't open.
	bool open_restart_cover( );

	// the new game's core: the cover's bar in percent, which stops moving
	// from then on; negative when this process has no cover.
	float restart_cover_percent( );

	// the new game's core: closes the cover; nothing when there is none.
	void close_restart_cover( );
}
