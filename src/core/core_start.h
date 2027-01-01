#pragma once

#include "boot_launch.h"

// the core's start-up before the engine loads, the same from both library entries: p2sr_core_start on Windows, the
// game's main on Linux.
namespace p2sr {
	// the engine console doesn't exist yet when the core loads, so its first lines go to the debugger and to the boot
	// log, <user data>/logs/p2sr.log, which the boot step opened. callable before the core's globals exist.
	void early_log( const char* format, ... );

	// points early_log at the run's user data folder: -p2sr_data when given, else the player's. the library entries
	// call it as the core loads, before their first line; until then lines reach only the debugger.
	void use_user_data( const boot::launch_options_t& options );

	// starts the client in the user data folder from -p2sr_data (else the default), then sets up -p2sr_ui_test. false
	// when the client can't start (no user data folder); the game still runs then. -p2sr_test ends the process in a build
	// without the in-game tests.
	bool start_core( const boot::launch_options_t& options );

	// the game is over: stops the client and waits until everything it saves is on disk. the library entries call it
	// once the game's main has returned, on the main thread, while every other thread still runs. the process's own end
	// is too late: Windows ends the workers before the core's globals go.
	void stop_core( );
}
