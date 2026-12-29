#pragma once

#include <string>
#include <vector>

namespace p2sr {
	// where the game looks for its files, as whole paths (os::path_from_game). a VPK, by its directory file, comes before
	// any folder, and in each list the first one that has the file wins.
	struct mounted_content_t {
		std::vector< std::string > m_archives;
		std::vector< std::string > m_folders;

		bool operator==( const mounted_content_t& other ) const noexcept {
			return m_archives == other.m_archives && m_folders == other.m_folders;
		}
	};
}
