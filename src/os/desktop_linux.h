#pragma once

#include <string>
#include <vector>

// starting desktop programs from the game on Linux. Linux-only, for the
// *_linux.cpp files (shell, file picker); not part of os.h.
namespace p2sr::os {
	// the environment for a desktop program: the game's own runs under the
	// Steam Runtime, whose libraries and overlay would be loaded into the
	// file manager, browser or picker too. LD_PRELOAD goes, and the library
	// path is the one the runtime saved from before it started, if any.
	std::vector< std::string > desktop_environment( );
}
