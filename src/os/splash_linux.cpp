#include "splash.h"

// there is no film on Linux yet: the boot screen and a restart's cover do its work.
namespace p2sr::os {
	bool splash_installed( const std::string& ) {
		return false;
	}

	bool start_splash( const std::string&, const std::string&, std::int32_t, const std::string& ) {
		return false;
	}

	bool splash_plays( ) {
		return false;
	}

	bool splash_covers( ) {
		return false;
	}

	void hand_over_splash( std::uint32_t ) {
	}

	bool prepare_splash_end( ) {
		return false;
	}

	float end_splash( ) {
		return 0.0f;
	}

	void close_splash( ) {
	}
}
