#include "restart_cover.h"

// no restart on Linux yet (#1200), so no cover either.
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
