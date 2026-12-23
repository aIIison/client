#pragma once

#include <string>

// p2sr.exe lives outside the game folder, but launcher.dll and the modules it loads take
// the game's folder and command line from the process (docs/re/loader.md). these hooks
// make it report the game's instead. they patch Windows' kernelbase, which only the boot
// step loads, so they stay here.
namespace p2sr::boot {
	// from now on, GetModuleFileNameA/W report game_executable for the main module and
	// GetCommandLineA/W return command_line (both UTF-8 here); never undone. on failure
	// error says why and the game must not be started.
	bool install_game_identity( const std::string& game_executable, const std::string& command_line,
	                            std::string& error );
}
