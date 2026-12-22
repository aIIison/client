#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// modpacks: folders in <user data>/modpacks/<name>/ with loose files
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
		std::string m_pack;  // the modpack it belongs to
		// what AddVPKFile takes: the path without "_dir.vpk", or a single
		// file VPK's whole path, ".vpk" included (docs/re/modpacks.md).
		std::string  m_base;
		std::int64_t m_stamp{ };  // tells two VPKs at one base apart: a build's number, a modpack VPK's time and size
		// the client wrote it into its cache: built from the modpack's loose
		// files, or a copy of one of its own VPKs.
		bool m_built{ };
		// the modpack's own VPK it is a copy of (its directory file, or the
		// single file); empty for one built from loose files.
		std::string m_source;
		// it may hold a sound the game streams from its open file: never out
		// while a map is loaded. a modpack's own VPKs and the VPK the client
		// builds from its loose sounds; not the one of its loose materials
		// and models (read whole, or reloaded in the same frame).
		bool m_streams{ };
		// its modpack loads in Run mode (run_allowed) by the scan that made
		// it: on the approved list, or only allowed textures.
		// what its badge checks of what is mounted (unverified otherwise).
		bool m_run_allowed{ };
		// its modpack has a collision file: Run mode doesn't mount it.
		bool m_run_refused{ };
		// that scan's manifest_hash of its modpack: what the demos record.
		std::string                 m_manifest_hash;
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

	// whether after is before with some mounts taken out and the rest in the
	// same order: those come out alone, and nothing goes back in.
	bool removal_only( const std::vector< mount_t >& before, const std::vector< mount_t >& after ) noexcept;

	// the indices of before that come out when after follows it: those
	// taken out, for a removal_only( ) change; else every one in front of
	// the kept_tail( ).
	std::vector< std::size_t > leaving( const std::vector< mount_t >& before, const std::vector< mount_t >& after );

	// what can change now in a loaded map of a removal_only( ) change: before
	// with the mounts that come out and can't stream taken out, the ones
	// that may stream left for no map. before when it isn't
	// removal_only( ).
	std::vector< mount_t > removal_now( const std::vector< mount_t >& before, const std::vector< mount_t >& after );

	// what Run mode keeps: the mounts of the modpacks without a
	// collision file (mount_t::m_run_refused).
	std::vector< mount_t > run_mounts( const std::vector< mount_t >& mounts );

	// every path whose file the game would read from somewhere else, or
	// changed, when before (in priority order, first wins) becomes after:
	// what has to reload. sorted.
	std::vector< std::string > changed_paths( const std::vector< mount_t >& before,
	                                          const std::vector< mount_t >& after );

	// how a file whose winner changed reaches the running game
	// (docs/re/modpacks.md, "Live, at the next load, or not at all").
	enum class reload_t {
		material,  // a .vmt or .vtf under materials/: the material system reloads it in place
		model,     // a .mdl, .vvd, .vtx or .ani under models/: the engine reloads every loaded model
		sound,     // a .wav or .mp3 under sound/: read when the game first plays it; one played keeps its copy
		later,     // anything else: when the game loads it next
	};

	reload_t reload_kind( const std::string& path ) noexcept;

	// the paths changed_paths( ) found, by how they reach the game.
	struct changes_t {
		std::vector< std::string > m_materials;  // reload_t::material, sorted: what ReloadFilesInList asks for
		std::size_t                m_models{ };
		std::vector< std::string > m_sounds;  // reload_t::sound, sorted
		std::size_t                m_later{ };
	};

	changes_t sort_changes( const std::vector< std::string >& paths );

	// why a change of mounts can't be applied now.
	enum class wait_t {
		none,       // apply it now
		loading,    // a load runs: the engine reads files and the model cache fills
		streaming,  // a map is loaded, and a VPK a sound may stream from would come out
		models,     // a model's files change, and the engine's model reload wasn't found
		// a model's files change in a loaded map: they change as the level
		// shuts down, when no entity draws or thinks any more with
		// what it took from the old model.
		level_end,
	};

	// the rule a change of mounts from mounted to plan (first wins) follows
	// (docs/re/modpacks.md, "Crash safety while a map runs"): nothing while a
	// load runs; with no map loaded anything goes; in a map nothing that may
	// stream comes out, and models change only with the engine's model
	// reload, and only as the level shuts down. a change that has to wait
	// stays queued until it can apply.
	wait_t apply_wait( const std::vector< mount_t >& mounted, const std::vector< mount_t >& plan,
	                   const changes_t& changes, bool loading, bool map_loaded, bool models_reload );

	// a model's file under models/: .mdl, .vvd, .vtx (any LOD's or
	// renderer's, e.g. .dx90.vtx), .ani or .phy (collision).
	bool model_file( const std::string& path ) noexcept;

	// a collision file (.phy): a modpack with one never loads in Run mode.
	bool physics_file( const std::string& path ) noexcept;

	// a sound's file under sound/: .wav or .mp3.
	bool sound_file( const std::string& path ) noexcept;

	// a modpack's loose file the client packs into the VPK it builds from
	// its materials and models: everything under materials/, and
	// model_file( )s. its sound_file( )s go into a VPK of their own.
	bool packed_loose( const std::string& path ) noexcept;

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
	std::vector< pack_order_t > merge_order( const std::vector< pack_order_t >& saved,
	                                         const std::vector< std::string >&  found );
}
