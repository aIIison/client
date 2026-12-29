#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Valve's VPK format, version 1, as Portal 2's own pak01_dir.vpk uses it (docs/re/modpacks.md): a
// directory file <base>_dir.vpk lists each file's CRC-32, size and place in a numbered archive
// <base>_000.vpk. modpacks read their own VPKs' trees and write their loose files into one.
namespace p2sr::modpacks {
	// a file in a VPK: its path in the game's layout ("materials/a/b.vtf").
	struct vpk_file_t {
		std::string   m_path;
		std::uint32_t m_crc{ };
		std::uint32_t m_size{ };     // preload and archive bytes together
		std::uint32_t m_offset{ };   // in its archive
		std::uint16_t m_archive{ };  // the archive's number; the writer keeps every file in 0
	};

	// a VPK's header: its version, and its tree's size in bytes, which follows the header.
	struct vpk_header_t {
		std::uint32_t m_version{ };
		std::uint32_t m_size{ };       // the header's
		std::uint32_t m_tree_size{ };  // the tree's, after the header
	};

	// false for bytes that don't start with a version 1 or 2 VPK header. the game reads version 1 only:
	// its file system stops the game with an error on any other (docs/re/modpacks.md "A modpack's own
	// VPKs").
	bool read_vpk_header( const std::string& bytes, vpk_header_t& header );

	// the files a directory file's bytes list, paths in lowercase with '/'. false for anything that
	// isn't a version 1 or 2 VPK directory or runs past its end; files then holds what was read before.
	bool read_vpk_directory( const std::string& bytes, std::vector< vpk_file_t >& files );

	// a VPK's header and tree, and none of its data: a single file VPK holds its data after the tree. false for a file that
	// can't be read or isn't a version 1 or 2 VPK.
	bool read_vpk_tree( const std::string& path, std::string& bytes, vpk_header_t& header );

	// a version 1 directory file for files, every one in archive 0 at its offset, without preload
	// bytes. paths are kept as given; an empty or a too long one (over 255 bytes) makes it return
	// empty.
	std::string write_vpk_directory( const std::vector< vpk_file_t >& files );
}
