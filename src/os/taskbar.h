#pragma once

#include <string>

// whose button the running game has on the taskbar or dock: the client's, so that a pin made there starts the client as
// its shortcut does. left alone, the system guesses from the program that opened the window.
namespace p2sr::os {
	// the boot step, before the game has a window. on Windows this process gets the app ID the client's shortcuts have, on
	// Linux the game's window gets the class that the client's menu entry names.
	void claim_taskbar_button( );

	// the game's window: what a pin of it starts (program, the client's own), and its name and icon there. false when it
	// isn't a window or the system refuses. nothing to do on Linux, where the menu entry says all of it.
	bool claim_window( void* window, const std::string& program );

	// takes that back; Windows asks for it before the window is gone.
	void release_window( void* window ) noexcept;

	// where Windows keeps the shortcuts pinned to the player's taskbar; empty on Linux.
	std::string pins_folder( );

	// gives a pin from before the shortcuts had an app ID the client's, or it and the running game are two buttons. only
	// shortcuts in folder that start program without arguments. how many it changed; none on Linux.
	int claim_pins( const std::string& folder, const std::string& program );
}
