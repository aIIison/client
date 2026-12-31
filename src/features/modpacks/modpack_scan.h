#pragma once

#include "modpack_approval.h"
#include "modpack_files.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the disk side of modpacks: what their folders hold, the VPKs the client builds from loose files
// and the copies of a modpack's own VPKs (docs/re/modpacks.md "The VPK format"). it runs on the
// modpacks' worker and writes only to the client's cache folder; a modpack folder is only read.
namespace p2sr::modpacks {
	// a loose file of a modpack: where it is, relative to the modpack's folder as the disk spells it,
	// and its state in the game's layout.
	struct loose_file_t {
		std::string  m_source;
		file_state_t m_state;
	};

	// what one modpack holds, for its row on the Mods & modpacks page.
	struct pack_info_t {
		std::string   m_name;
		bool          m_enabled{ };
		std::size_t   m_materials{ };  // loose files under materials/
		std::size_t   m_models{ };     // loose model files under models/
		std::size_t   m_sounds{ };     // loose .wav and .mp3 files under sound/
		std::size_t   m_vpks{ };       // its own VPKs: single files and _dir sets
		std::size_t   m_unused{ };     // other loose files, and any file whose name has no text: not loaded
		std::uint64_t m_bytes{ };      // what the client mounts of it
		std::string   m_error;         // why it isn't mounted, or part of it

		// the first file it supplies, in path order, that isn't a texture on the allowed list, or a VPK
		// that can't be read. empty when every one is: it then loads in Run mode without approval.
		std::string m_unlisted;

		// the first collision file (physics_file) it supplies, in path order: Run mode never loads it,
		// approved or not.
		std::string m_physics_file;

		// in Run mode, why it isn't mounted though it is on. set by Modpacks, not the scan.
		std::string m_run_refusal;

		// its content, read when it is mounted: every file's path and hash, their manifest_hash, and
		// whether an approved list has it; m_approval says why not. empty, and not approved, for a
		// pack that isn't mounted.
		manifest_t  m_manifest;
		std::string m_manifest_hash;
		bool        m_approved{ };
		std::string m_approval;
	};

	// a file the scan hashed, kept so the next scan hashes only what changed:
	// where it is on disk, its size and write time when it was read.
	struct hashed_file_t {
		std::string   m_file;
		std::uint64_t m_size{ };
		std::int64_t  m_stamp{ };
		std::string   m_hash;
		std::uint32_t m_crc{ };  // a VPK's
	};

	// whether Run mode mounts it: approved, or every file it
	// supplies is an allowed texture.
	inline bool run_allowed( const pack_info_t& pack ) noexcept {
		return pack.m_approved || pack.m_unlisted.empty( );
	}

	// shown with a switched-on modpack that isn't allowed: it still loads, in
	// every mode, and a run using it is unverified.
	inline bool run_warned( const pack_info_t& pack ) noexcept {
		return pack.m_enabled && !run_allowed( pack );
	}

	inline constexpr const char* run_warning = "Not approved for runs. Runs using this pack may be banned.";

	// what a scan asks for.
	struct scan_job_t {
		std::string                  m_packs_folder;      // <user data>/modpacks
		std::string                  m_cache_folder;      // <user data>/cache/modpacks: the built and copied VPKs
		std::vector< pack_order_t >  m_order;             // the saved order
		std::vector< mount_t >       m_mounted;           // what is mounted now: kept, and reused when unchanged
		std::uint32_t                m_generation{ };     // the last build's number
		bool                         m_list_only{ };      // read the list, build and mount nothing
		std::vector< hashed_file_t > m_hashes;            // the last scan's, sorted by m_file
		const approved_pack_t*       m_approved_list{ };  // null: approved_modpacks( )
		const std::atomic_bool*      m_stop{ };           // optional; set to give up before the next modpack
	};

	// what a scan found and built.
	struct scan_result_t {
		std::vector< pack_order_t >  m_order;     // the saved order with the modpacks found
		std::vector< pack_info_t >   m_packs;     // in that order
		std::vector< std::string >   m_left_out;  // the modpacks left out for their names (found_packs_t)
		std::vector< mount_t >       m_mounts;    // what to mount, first wins
		std::uint32_t                m_generation{ };
		std::string                  m_error;   // the folder itself couldn't be read
		std::vector< hashed_file_t > m_hashes;  // every file hashed, sorted by m_file
	};

	// the names of the modpacks in the modpacks folder, sorted.
	struct found_packs_t {
		std::vector< std::string > m_names;     // the ones valid_pack_name takes
		std::vector< std::string > m_left_out;  // the ones it refuses: they aren't listed, only named
	};

	// the modpacks in folder: its folders, and the VPKs at its top (a single
	// file, or a directory file; a directory file's archives go with it),
	// named as the file is. a name that starts with a dot is passed over.
	found_packs_t find_packs( const std::string& folder );

	// the order merged with the modpacks found, every enabled one scanned: its loose files built into
	// VPKs, its own VPKs copied and every file hashed, each only when it changed. the cache's VPKs that
	// nothing mounts are deleted.
	scan_result_t scan( const scan_job_t& job );

	// writes files (read from folder + m_source, stored at their path in the game's layout) into
	// <base>_dir.vpk and <base>_000.vpk. false, with error set and nothing left behind, when a file
	// can't be read or they don't fit one archive.
	bool build_vpk( const std::string& folder, const std::vector< loose_file_t >& files, const std::string& base,
	                std::string& error );
}
