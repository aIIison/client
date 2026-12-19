#include "restart_cover.h"

// no cover window on Linux (#1200): the game shows its switching screen,
// waits the core's 3 s for a cover that never comes, and quits; the new
// game's boot screen follows.
namespace p2sr::os {
	void name_restart_cover( const std::string&, float ) {
	}

	void allow_restart_cover( std::uint32_t ) {
	}

	bool restart_cover_shown( std::uint32_t ) {
		return false;
	}

	bool open_restart_cover( ) {
		return false;
	}

	float restart_cover_percent( ) {
		return -1.0f;
	}

	void close_restart_cover( ) {
	}
}
