#pragma once

#include <string>

// p2sr.exe lives outside the game folder, but launcher.dll and the modules it
// loads take the base dir, the filesystem_stdio.dll path and the command line
// from the process (docs/re/loader.md). these hooks make the process report
// the game's executable and command line instead. they belong in os/ and move
// there once task 0.6 (#17) lands.
namespace p2sr::boot {
	// from now on, GetModuleFileNameA/W report game_executable for the main
	// module and GetCommandLineA/W return command_line (both UTF-8 here).
	// patches kernelbase in memory, process-wide, and never undoes it. every
	// target is checked before the first write; on failure error says why and
	// the game must not be started.
	bool install_game_identity( const std::string& game_executable, const std::string& command_line, std::string& error );
}
