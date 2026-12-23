#pragma once

#include "abi.h"
#include "interfaces/sound.h"
#include "module.h"
#include "sound_mixer.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace p2sr {

	namespace game {
		struct engine_signatures_t;
	}

	namespace sdk {
		class IFileSystem;
	}

	// the reload of changed sounds (docs/re/modpacks.md "Sounds"). the engine keeps the CAudioSource of every sound it
	// has played, with the header it read and its data, and a cache of headers by file (audiosourcecache), whose size
	// check runs once. so a changed sound file plays the old data until both are dropped.
	//
	// reload( ) does that as the map load's purge does for sounds the new map doesn't use. the next play makes a new
	// source from the file the file system finds now. nothing is hooked. game thread only, never per frame.
	class SoundReload {
	public:
		using contains_fn_t = bool ( * )( void* context, const char* name );

		struct result_t {
			std::size_t m_reloaded{ };  // sounds the engine had loaded: dropped, and read again when next played
			std::size_t m_playing{ };   // changed sounds a channel was playing: left as they were
		};

		// everything it needs is known on this OS.
		static bool supported( const game::engine_signatures_t& signatures ) noexcept;

		// false, with nothing kept, when a signature isn't found once in engine or tier0 lacks the mutex's exports.
		bool install( const Module& engine, const game::engine_signatures_t& signatures );

		// call it before the engine's sound shutdown, which writes a changed header cache back into the game's folder:
		// this marks the cache unchanged.
		void remove( ) noexcept;

		bool installed( ) const noexcept {
			return m_sounds != nullptr;
		}

		// reloads every sound the engine has loaded whose file contains( name ) is true for; name is "sound/<path>" in
		// lowercase with '/'. a sound a channel plays right now is left alone.
		//
		// only while no map is loaded, and not in the frame one was left: with a map loaded the header cache's rebuild
		// goes into the map's own cache, which the level's shutdown tears down.
		result_t reload( contains_fn_t contains, void* context );

		// the header cache the game ships never looks at the files: a file it doesn't list is "missing", and a listed
		// one keeps its header. on, a sound it doesn't list, or whose file changed ("sound/<path>"), has its header
		// read from the file when its source is next made; a loaded one keeps its source. off, it is as the game does
		// it.
		void read_files( bool on, sdk::IFileSystem& file_system, const std::vector< std::string >& changed );

	private:
		// the game's own header cache; null when it isn't what is expected.
		sdk::sound_header_cache_t* headers( ) const noexcept;
		void                       set_reads_files( sdk::sound_header_cache_t& cache, bool on ) noexcept;

		struct target_t {
			sdk::CSfxTable* m_sfx;
			int             m_type;
			bool            m_playing;
			bool            m_loaded;  // it had a source: the engine played or precached it
		};

		// the loaded sounds whose file changed, in the table's order. false when the table isn't a tree as it should
		// be; then nothing may be touched.
		bool find_changed( contains_fn_t contains, void* context, std::vector< target_t >& targets ) const;

		// marks the targets a channel plays, and takes the source off the others.
		void drop_sources( std::vector< target_t >& targets );

		sound_mixer_t                   m_mixer{ };
		const sdk::sfx_table_map_t*     m_sounds{ };
		sdk::CAudioSourceCache* const*  m_cache{ };   // audiosourcecache
		std::ptrdiff_t                  m_master{ };  // its master cache's offset
		bool                            m_reads_files{ };
		std::uint8_t                    m_never_checked{ };  // the cache's own flag while m_reads_files
		bool                            m_changed_headers{ };
		sdk::CAsyncWavDataCache* const* m_wave_cache{ };  // the async wave data cache
		ModuleWatch                     m_owner;
	};

	// a sound's file in the game's layout from its name in the engine's table ("*Music/A.wav", with the sound
	// characters that pick a mixing mode in front): "sound/music/a.wav". empty for a name with nothing left.
	std::string sound_file_path( const char* name );

	// the audio source type the engine's header cache rebuilds a file as: 1 for a .wav, 2 for an .mp3, 0 for anything
	// else, which it doesn't rebuild.
	int sound_source_type( const std::string& path ) noexcept;

}
