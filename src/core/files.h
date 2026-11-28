#pragma once

#include <cstddef>
#include <string>

// whole-file reads and writes for the client's own files. paths are UTF-8 on
// both OSes (a user name may have any letter in it), so these are the way to
// open one; the C library's fopen and the char* streams read a Windows path
// in the ANSI code page.
namespace p2sr {
	// more than any file the client reads whole: settings, trigger sets,
	// manifests, Steam's library files.
	inline constexpr std::size_t max_read_size{ 16 * 1024 * 1024 };

	// the whole file into out; false, with out empty, when it can't be opened
	// or read, or holds more than max bytes.
	bool read_file( const std::string& path, std::string& out, std::size_t max = max_read_size );

	// replaces the file through a temporary and a rename, so a crash mid-write
	// leaves the old file whole.
	bool write_file( const std::string& path, const std::string& text );

	// renames a file the client can't use to <path>.corrupt-<unix time>[-n],
	// so the user keeps it while a fresh one starts. the new path, or empty
	// when it couldn't be moved.
	std::string move_aside( const std::string& path );
}
