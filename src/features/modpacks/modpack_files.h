#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// modpacks (#230): folders in <user data>/modpacks/<name>/ with loose files
// in the game's layout or VPKs, mounted at runtime as VPKs at the head of the
// file system's VPK list (docs/re/modpacks.md). this file is the pure part:
// the saved order, what a mount holds, and which files a change of mounts
// changes, so a reload touches only those.
namespace p2sr::modpacks {
	// a file of a mount: its path in the game's layout (lowercase, '/'), its
	// size and a stamp: the write time for a loose file, the CRC for a VPK's.
	struct file_state_t {
		std::string   m_path;
		std::uint64_t m_size{ };
		std::int64_t  m_stamp{ };
	};

	// one VPK the client mounts.
	struct mount_t {
		std::string  m_pack;      // the modpack it belongs to
		std::string  m_base;      // what AddVPKFile takes: the path without "_dir.vpk"
		std::int64_t m_stamp{ };  // tells two VPKs at one base apart: a build's number, a modpack VPK's time and size
		// the client wrote it from the modpack's loose materials: nothing
		// streams from it, so it may come out while a map runs.
		bool                        m_built{ };
		std::vector< file_state_t > m_files;  // sorted by path
	};

	// a modpack in the player's order, and whether it is on.
	struct pack_order_t {
		std::string m_name;
		bool        m_enabled{ };
	};

	// the same VPK: base and stamp.
	bool same_mount( const mount_t& left, const mount_t& right ) noexcept;

	// how many mounts at the end of before are at the end of after too, in
	// the same order: they stay mounted. mounts go to the head of the list,
	// so everything in front of them comes out and goes back in.
	std::size_t kept_tail( const std::vector< mount_t >& before, const std::vector< mount_t >& after ) noexcept;

	// every path whose file the game would read from somewhere else, or
	// changed, when before (in priority order, first wins) becomes after:
	// what has to reload. sorted.
	std::vector< std::string > changed_paths( const std::vector< mount_t >& before, const std::vector< mount_t >& after );

	// the material system reloads it in place: a material or a texture.
	bool reloads_live( const std::string& path ) noexcept;

	// a path in the game's layout as the index keeps it: lowercase, '/',
	// without a leading "./" or slash.
	std::string normalize_path( const char* path );

	// a modpack folder's name the client can mount and save: 1 to 48
	// letters, digits, spaces, '_', '-' or '.', not starting with '.'.
	bool valid_pack_name( const std::string& name ) noexcept;

	// the saved order: "name:1,name:0", first first. anything that doesn't
	// parse is left out.
	std::vector< pack_order_t > parse_order( const char* text );
	std::string                 format_order( const std::vector< pack_order_t >& order );

	// the saved order with the modpacks found: those gone are left out, new
	// ones join at the end, switched off.
	std::vector< pack_order_t > merge_order( const std::vector< pack_order_t >& saved, const std::vector< std::string >& found );
}
