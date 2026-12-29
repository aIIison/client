#pragma once

#include <cstdint>

// how the game's opens and closes reach the file guard (guard_files.cpp), and how it closes a handle for good:
// ntdll's calls on Windows, for wait objects too, and the C library's streams on Linux. a handle is the OS handle, or
// the FILE*.
namespace p2sr::savestates::guards::files {

	enum class object_t : std::uint8_t {
		file,
		written_file,  // opened with write access
		wait_object,   // an event, a semaphore or a mutex
	};

	bool install_hooks( );
	void close_file( std::uintptr_t handle );

	// the game opened or made one.
	void opened( std::uintptr_t handle, object_t object );

	// something closes a handle. false when a savestate still refers to it:
	// the close must report success and leave it open.
	bool closing( std::uintptr_t handle );

}
