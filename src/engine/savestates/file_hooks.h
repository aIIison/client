#pragma once

#include <cstdint>

// how the game's opens and closes reach the file guard (guard_files.cpp),
// and how it closes a file for good: ntdll's file calls on Windows, the C
// library's streams on Linux. a handle is the OS handle, or the FILE*.
namespace p2sr::savestates::guards::files {

	bool install_hooks( );
	void close_file( std::uintptr_t handle );

	// the game opened a file.
	void opened( std::uintptr_t handle, bool writable );

	// something closes a handle. false when a savestate still refers to it:
	// the close must report success and leave it open.
	bool closing( std::uintptr_t handle );

}
