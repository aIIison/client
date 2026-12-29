#pragma once

// the modpack folders the tests share.

#include "test_support.h"

#include "files.h"
#include "modpacks/level_reload.h"
#include "modpacks/modpack_approval.h"
#include "modpacks/modpack_files.h"
#include "modpacks/modpack_scan.h"
#include "modpacks/modpack_watch.h"
#include "modpacks/modpacks.h"
#include "modpacks/vpk.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace p2sr::tests {
	using modpacks::file_state_t;
	using modpacks::mount_t;
	using modpacks::pack_info_t;
	using modpacks::scan_result_t;
	namespace fs = std::filesystem;

	inline bool write_in( const TempFolder& folder, const char* name, const std::string& text ) {
		std::error_code error;
		fs::create_directories( fs::u8path( folder.file( name ) ).parent_path( ), error );

		return write_file( folder.file( name ), text );
	}

	inline mount_t make_mount( const char* pack, const char* base, std::int64_t stamp,
	                           std::vector< file_state_t > files ) {
		mount_t mount;
		mount.m_pack  = pack;
		mount.m_base  = base;
		mount.m_stamp = stamp;
		mount.m_built = true;
		mount.m_files = std::move( files );

		return mount;
	}

	// the scanned pack of this name, which the test knows is there.
	inline const pack_info_t& find_pack( const scan_result_t& result, const char* name ) {
		return *std::find_if( result.m_packs.begin( ), result.m_packs.end( ),
		                      [ name ]( const pack_info_t& pack ) { return pack.m_name == name; } );
	}
}
