#pragma once

#include <string>

// the VPKs that come with Portal 2: a demo names one of them instead of listing its entries. where each hash is from, and
// how to check it, is in docs/verification.md, "The game's own VPKs".
namespace p2sr::demos {
	struct stock_archive_t {
		const char* m_file;
		const char* m_blake3;  // of the directory file
	};

	// clang-format off
	inline constexpr stock_archive_t stock_archives[]{
	    { "portal2/pak01_dir.vpk",      "2de964a17a38d63464576c207b3b37c4f1d6f285d19bfd12b8583121adf30d21" },
	    { "portal2_dlc1/pak01_dir.vpk", "89087377293b65a85889e8ac1e975d73cfb619ccf8eaf17922fa67a7d2363438" },
	    { "portal2_dlc2/pak01_dir.vpk", "181007dca158984e3cdc003138d6d7c2206cbfd8cec0688b1b42b087b650d5b1" },
	    { "update/pak01_dir.vpk",       "f9a967c46697ba441e93939b558c631a030b8c74d45c3d3bd67aaa8214220fa3" },
	};
	// clang-format on

	// the one whose directory file has this BLAKE3, or null.
	inline const char* stock_file( const std::string& blake3 ) {
		for( const stock_archive_t& stock : stock_archives ) {
			if( blake3 == stock.m_blake3 )
				return stock.m_file;
		}

		return nullptr;
	}
}
