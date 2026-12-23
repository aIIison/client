#pragma once

#include <string>
#include <vector>

// starting desktop programs from the game, for the *_linux.cpp files only.
namespace p2sr::os {
	// the environment for a desktop program, without the Steam Runtime's libraries and
	// overlay, which the game runs under: LD_PRELOAD goes, and the library path is the
	// one the runtime saved from before it started, if any.
	std::vector< std::string > desktop_environment( );
}
