#include "taskbar.h"

#include "user_data.h"

namespace p2sr::os {
	// the class is the name of the menu entry's file, p2sr-client.desktop (scripts/install.sh): desktops look for that name
	// too, so an entry from before it had a StartupWMClass is found as well.
	void claim_taskbar_button( ) {
		set_environment_default( "SDL_VIDEO_X11_WMCLASS", "p2sr-client" );
	}

	bool claim_window( void*, const std::string& ) {
		return false;
	}

	void release_window( void* ) noexcept {
	}

	std::string pins_folder( ) {
		return { };
	}

	int claim_pins( const std::string&, const std::string& ) {
		return 0;
	}
}
