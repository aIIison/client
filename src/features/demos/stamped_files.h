#pragma once

#include "stamp_format.h"

#include <map>
#include <string>
#include <vector>

// which files a demo's data names: the game files a run depends on (run_files), and the loaded libraries its
// record lists (classify). demo_stamps.h hashes them and writes them into the demo.
namespace p2sr::demos {
	// a path folded for comparing: '/' separators, lower case.
	std::string fold_path( const std::string& path );

	// -- the game's files --

	// the game files a run's checksums cover, as SourceAutoRecord picks them: paths relative to game_root with
	// '/', found under its portal2* and update folders. reads the disk: a worker's.
	std::vector< std::string > run_files( const std::string& game_root );

	// whether a path (with '/') is one run_files( ) takes: scripts, talker files, the DLC folders' VPKs past the
	// two Valve shipped, and the VPK directories of the base game and those two, which hold every stock map's CRC.
	bool run_file( const std::string& path ) noexcept;

	// -- the loaded libraries --

	// a loaded module as the record lists it.
	struct stamp_module_t {
		stamp::kind_t m_kind;
		std::string   m_name;
		std::string   m_file;
		std::string   m_path;  // where to hash it
	};

	// what classify( ) compares a library's path with, each folded.
	struct classify_t {
		std::string                          m_client_library;
		std::string                          m_game_root;
		std::vector< std::string >           m_mods;   // the native mods' libraries
		std::map< std::string, std::string > m_names;  // library -> registered name
	};

	// where a library at path belongs in the record; paths have either separator and compare without case.
	// false for one that isn't listed: Steam's, the system's, drivers, the Vulkan loader, overlays.
	bool classify( const classify_t& where, const char* path, bool server_plugin, stamp_module_t& out );
}
