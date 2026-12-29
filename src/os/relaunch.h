#pragma once

#include <cstdint>
#include <string>

// starting the game again from inside it: the boot binary with its own command
// line, as a process of its own that waits for this one to exit. the boot step
// keeps what that takes in the environment.
namespace p2sr::os {
	// the boot step: keeps its own path and command line, as it was started,
	// in this process's environment for the core's restart.
	void remember_boot( const std::string& path, const std::string& command_line );

	// the boot step, after remember_boot: whether this is a restart inside of a container that the first start's
	// command made around the game. never on Windows, or when the command makes none.
	bool restarted_in_container( );

	// the boot step this game started from; empty when it started without one.
	std::string boot_program( );

	// whether that one can be started again.
	bool can_relaunch( );

	// starts the boot step again with its command line, as a process of its
	// own that outlives this one and waits for it to exit. its id in id;
	// false with the reason in problem when it couldn't start.
	bool relaunch_after_exit( std::uint32_t& id, std::string& problem );

	// how long the boot step gives the game before.
	inline constexpr std::uint32_t previous_game_wait_ms{ 120000 };

	// the boot step: a restart's new process waits here until the game it
	// replaces has exited, at most timeout_ms. true when none was named or
	// it exited; false with the reason in problem when it didn't in time.
	bool wait_for_previous_game( std::uint32_t timeout_ms, std::string& problem );
}
