#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Valve's VPK format, version 1, as Portal 2's own pak01_dir.vpk and its DLC
// use it (docs/re/modpacks.md): a directory file <base>_dir.vpk, a tree of
// extension, folder and name with each file's CRC-32, size and place in a
// numbered archive <base>_000.vpk. modpacks read a modpack's own VPKs' trees
// to know what they hold, and write their loose files into one.
namespace p2sr::modpacks {
	// a file in a VPK: its path in the game's layout ("materials/a/b.vtf").
	struct vpk_file_t {
		std::string   m_path;
		std::uint32_t m_crc{ };
		std::uint32_t m_size{ };    // preload and archive bytes together
		std::uint32_t m_offset{ };  // in archive 0, for the writer
	};

	// the CRC-32 every VPK entry carries (the zlib one); continue a running
	// one by passing it back as crc.
	std::uint32_t crc32( const void* data, std::size_t size, std::uint32_t crc = 0 ) noexcept;

	// the files a directory file's bytes list, paths in lowercase with '/'.
	// false for anything that isn't a version 1 or 2 VPK directory or runs
	// past its end; files then holds what was read before.
	bool read_vpk_directory( const std::string& bytes, std::vector< vpk_file_t >& files );

	// a version 1 directory file for files, every one in archive 0 at its
	// offset, without preload bytes. paths are kept as given; an empty or
	// a too long one (over 255 bytes) makes it return empty.
	std::string write_vpk_directory( const std::vector< vpk_file_t >& files );
}
