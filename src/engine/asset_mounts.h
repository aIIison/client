#pragma once

#include "model_reload.h"
#include "sound_reload.h"

#include <cstddef>
#include <string>
#include <vector>

namespace p2sr {

	namespace game {
		struct engine_signatures_t;
	}

	namespace sdk {
		class ICvar;
		class IFileSystem;
		class IMaterialSystem;
	}

	// the engine side of modpacks (#230, docs/re/modpacks.md): VPKs mounted
	// at the head of the file system's VPK list, which every relative open
	// searches before any folder, so a mounted VPK wins over the game's own
	// files and its DLC, the way an extra DLC folder's VPK does; and the
	// material system's reload of the materials and textures whose file
	// changed, and the engine's reload of every loaded model (#415) and of
	// the changed sounds (#416). no hook: the file system's own AddVPKFile
	// and RemoveVPKFile, the material system's own ReloadFilesInList,
	// r_flushlod's callback and the sound purge's own steps. game thread
	// only, never per frame, and never while a load runs.
	class AssetMounts {
	public:
		using contains_fn_t = bool ( * )( void* context, const char* name );

		AssetMounts( )                               = default;
		AssetMounts( const AssetMounts& )            = delete;
		AssetMounts& operator=( const AssetMounts& ) = delete;

		// the slots for it are known on this OS.
		static bool supported( const game::engine_signatures_t& signatures ) noexcept;

		// false, with nothing changed, when an interface is missing or a slot
		// is unknown on this OS. the model and sound reloads are optional:
		// without the console or its command, models_reload( ) is false,
		// without the sound globals sounds_reload( ).
		bool install( sdk::IFileSystem* file_system, sdk::IMaterialSystem* material_system, sdk::ICvar* cvar, const Module& engine, const Module& tier0,
		              const game::engine_signatures_t& signatures );

		// unmounts every VPK it mounted, while the file system is still
		// loaded (the bridge's remove_hooks); safe to call twice. it isn't
		// called on destruction: at process exit the module may be gone.
		void remove( );

		bool installed( ) const noexcept {
			return m_file_system != nullptr;
		}

		// base is the VPK's path without "_dir.vpk" (absolute, either slash),
		// what AddVPKFile takes; it opens <base>_dir.vpk and its archives
		// <base>_000.vpk and on. at the head of the list, so it wins over
		// every VPK mounted before it. a base already mounted stays where it is.
		void mount( const char* base );

		// takes a VPK this mounted out of the list. the file system closes its
		// files, so a file the engine still has open from it can't be read
		// any more: only for VPKs nothing streams from (docs/re/modpacks.md).
		void unmount( const char* base );

		// waits for the file system's queued asynchronous reads, as the file
		// system does itself before a search path changes.
		void finish_reads( );

		// before mounts change: the material system runs single-threaded for
		// the rest of the frame, as for mat_reloadmaterial, so its render
		// thread opens no file, and the queued reads finish.
		void settle( );

		// reloads every material and texture whose file contains( name ) is
		// true for: names are "materials/<name>.vmt" and "materials/<name>.vtf"
		// as the material system spells them (any case, either slash). after
		// settle( ), in the same frame.
		void reload_files( contains_fn_t contains, void* context );

		// every material and texture, as mat_reloadallmaterials and
		// mat_reloadtextures do: the fallback when too much changed.
		void reload_all( );

		// changed models reload in the running map: the model reload was
		// found on this OS.
		bool models_reload( ) const noexcept {
			return m_models.installed( );
		}

		// every loaded model, read again from what the file system finds
		// now: the model cache's data but collision, and the client's and
		// the server's per-entity model data (docs/re/modpacks.md
		// "Models"). after settle( ), in the same frame; false without it.
		bool reload_models( );

		// changed sounds the engine had loaded are read again when they next
		// play: the sound reload was found on this OS.
		bool sounds_reload( ) const noexcept {
			return m_sounds.installed( );
		}

		// every loaded sound whose file contains( "sound/<path>" ) is true
		// for, but those a channel plays (docs/re/modpacks.md "Sounds").
		// after the mounts changed, in the same frame.
		SoundReload::result_t reload_sounds( contains_fn_t contains, void* context );

	private:
		sdk::IFileSystem*          m_file_system{ };
		sdk::IMaterialSystem*      m_material_system{ };
		std::size_t                m_add_vpk_slot{ };
		std::size_t                m_remove_vpk_slot{ };
		std::size_t                m_finish_reads_slot{ };
		std::size_t                m_reload_files_slot{ };
		ModelReload                m_models;
		SoundReload                m_sounds;
		std::vector< std::string > m_mounted;  // what remove( ) takes out
	};

}
