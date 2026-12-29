#pragma once

#include <string>
#include <vector>

// starting desktop programs from the game, for the *_linux.cpp files only.
namespace p2sr::os {
	// the environment for a desktop program, without the Steam Runtime's libraries and
	// overlay, which the game runs under: LD_PRELOAD goes, and the library path and PATH
	// are the ones the runtime saved from before it started, if any.
	std::vector< std::string > desktop_environment( );

	// the system's own program of that name; empty when it isn't installed. the runtime has
	// some of its own first in PATH, zenity among them, which don't run without its libraries.
	std::string find_desktop_program( const std::string& name );

	// how a desktop program ended, and what it printed.
	struct program_result_t {
		bool        m_ran{ };  // false: not installed, or it couldn't start
		int         m_code{ };
		std::string m_output;
	};

	// runs a program, such as zenity, and waits for it to end.
	program_result_t run_desktop_program( std::vector< std::string > arguments );
}
