#include "relaunch.h"

// the restart isn't on Linux yet (#LINUX_PORT): the boot step execs the game,
// so a new one has to be started from the game's process, outside the
// Steam runtime's container. the core reports it can't, and the restart
// buttons don't show.
namespace p2sr::os {
	void remember_boot( const std::string&, const std::string& ) {
	}

	bool can_relaunch( ) {
		return false;
	}

	bool relaunch_after_exit( std::uint32_t&, std::string& problem ) {
		problem = "restarting the game isn't supported on Linux yet";
		return false;
	}

	bool wait_for_previous_game( std::uint32_t, std::string& ) {
		return true;
	}
}
