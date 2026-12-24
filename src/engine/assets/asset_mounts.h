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

	// the engine side of modpacks (docs/re/modpacks.md): mounts VPKs at the head of the file system's list, which every
	// relative open searches before any folder, and reloads what changed. it hooks nothing. game thread only, never per
	// frame or while a load runs.
	class AssetMounts {
	public:
		using contains_fn_t = bool ( * )( void* context, const char* name );

		AssetMounts( )                               = default;
		AssetMounts( const AssetMounts& )            = delete;
		AssetMounts& operator=( const AssetMounts& ) = delete;

		// the VMT slots it needs are known on this OS.
		static bool supported( const game::engine_signatures_t& signatures ) noexcept;

		// false, with nothing changed, when an interface is missing or a slot is unknown on this OS. the reloads of
		// models and sounds are optional: without what they need, models_reload( ) or sounds_reload( ) is false.
		bool install( sdk::IFileSystem* file_system, sdk::IMaterialSystem* material_system, sdk::ICvar* cvar,
		              const Module& engine, const game::engine_signatures_t& signatures );

		// unmounts every VPK it mounted, while the file system is still loaded (the bridge's remove_hooks). safe to
		// call twice. it isn't called on destruction: at process exit the module may be gone.
		void remove( );

		bool installed( ) const noexcept {
			return m_file_system != nullptr;
		}

		// puts a VPK at the head of the list, so it wins over every VPK mounted before it. base is what AddVPKFile
		// takes: the VPK's absolute path without "_dir.vpk", with either slash. the file system opens <base>_dir.vpk
		// and its archives, <base>_000.vpk and on. a base already mounted stays where it is.
		void mount( const char* base );

		// takes a VPK this mounted out of the list, only for VPKs nothing streams from: the file system closes its
		// files, so one the engine still has open can't be read any more (docs/re/modpacks.md).
		void unmount( const char* base );

		// waits for the file system's queued asynchronous reads, as the file system does itself before a search path
		// changes.
		void finish_reads( );

		// call it before mounts change. the queued reads finish, and the material system runs single-threaded for the
		// rest of the frame, as for mat_reloadmaterial, so its render thread opens no file.
		void settle( );

		// picks what ReloadFilesInList reloads: the files contains( name ) is true for. it notes whether a texture is
		// among them, whose materials then have to let go of its old handles (docs/re/modpacks.md "A texture's
		// handles").
		class ReloadGate {
		public:
			ReloadGate( contains_fn_t contains, void* context ) noexcept
			    : m_contains{ contains }, m_context{ context } {
			}

			// the contains_fn_t the material system's list calls, with the gate as its context.
			static bool contains( void* gate, const char* name );

			bool reloads_textures( ) const noexcept {
				return m_textures;
			}

		private:
			contains_fn_t m_contains;
			void*         m_context;
			bool          m_textures{ };
		};

		// reloads every material and texture whose file contains( name ) is true for, after settle( ) in the same
		// frame. names are "materials/<name>.vmt" or ".vtf", in any case and with either slash.
		void reload_files( contains_fn_t contains, void* context );

		// reloads every material and texture, as mat_reloadallmaterials and mat_reloadtextures do. for when too much
		// changed.
		void reload_all( );

		// changed models reload in the running map: the model reload was found on this OS.
		bool models_reload( ) const noexcept {
			return m_models.installed( );
		}

		// reads every loaded model again from what the file system finds now, after settle( ) in the same frame
		// (docs/re/modpacks.md "Models"). collision stays as it was. false where models_reload( ) is.
		bool reload_models( );

		// changed sounds the engine had loaded are read again when they next play: the sound reload was found on this
		// OS.
		bool sounds_reload( ) const noexcept {
			return m_sounds.installed( );
		}

		// reloads every loaded sound whose file contains( "sound/<path>" ) is true for, but those a channel plays
		// (docs/re/modpacks.md "Sounds"). only when no map is loaded, and never in the frame a map was left.
		SoundReload::result_t reload_sounds( contains_fn_t contains, void* context );

		// call it after mounts changed, with the sound files that changed ("sound/<path>"). on while a VPK that may
		// hold sounds is mounted: the game then reads those files' headers, not only the list it ships with.
		void read_sound_files( bool on, const std::vector< std::string >& changed ) {
			if( m_file_system )
				m_sounds.read_files( on, *m_file_system, changed );
		}

	private:
		// marks every material changed, so its shaders build their command buffers again at its next draw, with the
		// textures' handles as they are now.
		void mark_materials( );

		sdk::IFileSystem*          m_file_system{ };
		sdk::IMaterialSystem*      m_material_system{ };
		ModelReload                m_models;
		SoundReload                m_sounds;
		std::vector< std::string > m_mounted;  // what remove( ) takes out
	};

}
