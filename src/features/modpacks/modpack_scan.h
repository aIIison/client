#pragma once

#include "modpack_approval.h"
#include "modpack_files.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the disk side of modpacks (#230): what the modpack folders hold and the VPKs
// the client builds from a modpack's loose materials and models (#415) and
// from its loose sounds (#416), and the copies of its own VPKs (#606: a
// single .vpk, or a <name>_dir.vpk with its archives, at the top of its
// folder, or such a VPK at the top of the modpacks folder as a modpack of
// its own, #837; version 1 only, docs/re/modpacks.md "The VPK format").
// reads and writes files,
// so it runs on the modpacks' worker, never on the game thread. everything
// it writes goes to the client's own cache folder; a modpack folder is only
// read.
namespace p2sr::modpacks {
	// a loose file of a modpack: where it is, relative to the modpack's
	// folder as the disk spells it, and its state in the game's layout.
	struct loose_file_t {
		std::string  m_source;
		file_state_t m_state;
	};

	// what one modpack holds, for its row on the Modpacks page.
	struct pack_info_t {
		std::string   m_name;
		bool          m_enabled{ };
		std::size_t   m_materials{ };  // loose files under materials/
		std::size_t   m_models{ };     // loose model files under models/
		std::size_t   m_sounds{ };     // loose .wav and .mp3 files under sound/
		std::size_t   m_vpks{ };       // its own VPKs: single files and _dir sets
		std::size_t   m_unused{ };     // other loose files: not loaded
		std::uint64_t m_bytes{ };      // what the client mounts of it
		std::string   m_error;         // why it isn't mounted, or part of it
		// the first file it supplies, in path order, that isn't a texture on
		// the allowed list (#1338): a loose file in the game's layout, a file
		// in one of its VPKs, or a VPK that can't be read. empty when every
		// one is: it then loads in Run mode without approval.
		std::string m_unlisted;
		// the first collision file (physics_file) it supplies, in path order:
		// Run mode never loads it, approved or not (#1455).
		std::string m_physics_file;
		// in Run mode, why it isn't mounted though it is on. set by
		// Modpacks, not the scan.
		std::string m_run_refusal;
		// its content (#1013), read when it is mounted: every file's path
		// and hash, their manifest_hash, and whether that is on the approved
		// list; m_approval says why not. empty, and not approved, for a pack
		// that isn't mounted.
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
	};

	// whether Run mode mounts it (#1338): approved, or every file it
	// supplies is an allowed texture.
	inline bool run_allowed( const pack_info_t& pack ) noexcept {
		return pack.m_approved || pack.m_unlisted.empty( );
	}

	// shown with a switched-on modpack that isn't allowed: it still loads, in
	// every mode, and a run using it is unverified (#1455).
	inline bool run_warned( const pack_info_t& pack ) noexcept {
		return pack.m_enabled && !run_allowed( pack );
	}

	constexpr const char* run_warning = "Not approved for runs. Runs using this pack may be banned.";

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
	};

	// what a scan found and built.
	struct scan_result_t {
		std::vector< pack_order_t >  m_order;   // the saved order with the modpacks found
		std::vector< pack_info_t >   m_packs;   // in that order
		std::vector< mount_t >       m_mounts;  // what to mount, first wins
		std::uint32_t                m_generation{ };
		std::string                  m_error;   // the folder itself couldn't be read
		std::vector< hashed_file_t > m_hashes;  // every file hashed, sorted by m_file
	};

	// the modpacks in folder with a name valid_pack_name takes, sorted: its
	// folders, and the VPKs at its top (a single file, or a directory file;
	// a directory file's archives go with it), named as the file is.
	std::vector< std::string > find_packs( const std::string& folder );

	// the order merged with the modpacks found, every enabled one scanned
	// (its loose materials and models built into a VPK, its loose sounds
	// into another, its own VPKs copied, each when it changed, and every
	// file hashed for its manifest, again only when it changed), and the
	// cache's VPKs that nothing mounts deleted.
	scan_result_t scan( const scan_job_t& job );

	// writes files (read from folder + m_source, stored at their path in the
	// game's layout) into <base>_dir.vpk and <base>_000.vpk. false, with
	// error set and nothing left behind, when a file can't be read or they
	// don't fit one archive.
	bool build_vpk( const std::string& folder, const std::vector< loose_file_t >& files, const std::string& base, std::string& error );
}
