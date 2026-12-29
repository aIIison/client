#include "call_site.h"

// the hooks are imports of the game's own modules (patches_linux.cpp), so
// nothing else reaches them.
namespace p2sr::savestates::call_site {

	void set_game_modules( const char* ) {
	}

	bool game_caller( char*, std::size_t ) {
		return true;
	}

	bool wait_object_caller( ) {
		return true;
	}

}
