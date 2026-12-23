#pragma once

#include "held_files.h"

#include <cstdint>
#include <string>

// a content mod's files, read once as it loads: the hash that says whether it is approved, and the bytes the UI then
// shows (held_files.h), so what is hashed is what is seen.
namespace p2sr::mods {
	// a mod with more than this isn't read into memory, and so can't be approved.
	inline constexpr std::uintmax_t max_content_bytes{ 64u * 1024 * 1024 };

	struct content_files_t {
		held_files_t m_files;  // every file in the mod's folder; none when one of them couldn't be read

		// the BLAKE3 hash, as hex, of one line per file in path order, "<path> <the file's hash>\n"
		// (modpacks::manifest_hash). empty when a file couldn't be read, which m_problem names.
		std::string m_hash;
		std::string m_problem;
	};

	// manifest: the mod.json the loader read, so the file isn't read twice.
	content_files_t read_content( const std::string& folder, const std::string& manifest,
	                              std::uintmax_t max_bytes = max_content_bytes );
}
