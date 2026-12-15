#pragma once

#include <cstdint>
#include <string>

// starting the game again from inside it (#1019): the boot binary with its
// own command line, as a process of its own that waits for this one to
// exit before it starts the game. the boot step remembers its path and
// command line in the environment for the core (remember_boot), and waits
// at its start for the process a restart names (wait_for_previous_game).
// not part of os.h; relaunch_windows.cpp and relaunch_linux.cpp.
namespace p2sr::os {
	// the boot step: keeps its own path and command line, as it was started,
	// in this process's environment for the core's restart.
	void remember_boot( const std::string& path, const std::string& command_line );

	// whether the boot step this game started from can be started again.
	bool can_relaunch( );

	// starts the boot step again with its command line, as a process of its
	// own that outlives this one and waits for it to exit. its id in id;
	// false with the reason in problem when it couldn't start.
	bool relaunch_after_exit( std::uint32_t& id, std::string& problem );

	// the boot step: a restart's new process waits here until the game it
	// replaces has exited, at most timeout_ms. true when none was named or
	// it exited; false with the reason in problem when it didn't in time.
	bool wait_for_previous_game( std::uint32_t timeout_ms, std::string& problem );
}
