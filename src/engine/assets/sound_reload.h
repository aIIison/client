#pragma once

#include "abi.h"
#include "interfaces/sound.h"
#include "module.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace p2sr {

	namespace game {
		struct engine_signatures_t;
	}

	// the engine's reload of a changed sound (docs/re/modpacks.md
	// "Sounds"). the engine keeps every sound it has played in a table, each
	// with its CAudioSource: the header it read, and its data in the wave
	// data cache (or streamed from the open file); and a cache of headers by
	// file (audiosourcecache) whose size check runs once. so a sound file a
	// modpack mount changed plays the old data until both are dropped. this
	// does for each changed sound what the map load's sound purge does for
	// the sounds the new map doesn't use: the data unloaded, the source
	// deleted, and the header read again from the file (the cache's own
	// rebuild of one entry); the next play makes a new source from the file
	// the file system finds now. a sound a channel plays right now is left
	// alone. no hook: the engine's own globals and slots, game thread only,
	// never per frame.
	class SoundReload {
	public:
		using contains_fn_t = bool ( * )( void* context, const char* name );

		struct result_t {
			std::size_t m_reloaded{ };  // sounds the engine had loaded, dropped and read again when next played
			std::size_t m_playing{ };   // changed sounds a channel was playing: left as they were
		};

		// everything it needs is known on this OS.
		static bool supported( const game::engine_signatures_t& signatures ) noexcept;

		// false, with nothing kept, when a signature isn't found once in
		// engine or tier0 lacks the mutex's exports.
		bool install( const Module& engine, const game::engine_signatures_t& signatures );
		void remove( ) noexcept;

		bool installed( ) const noexcept {
			return m_sounds != nullptr;
		}

		// every sound the engine has loaded whose file contains( name ) is
		// true for, as "sound/<path>" in the game's layout (lowercase, '/').
		// only while no map is loaded, and not in the frame one was left:
		// with a map loaded the header cache's rebuild goes into the
		// map's own cache, which the level's shutdown tears down.
		result_t reload( contains_fn_t contains, void* context );

	private:
		using mutex_fn_t = void( P2SR_THISCALL* )( void* mutex );

		struct target_t {
			sdk::CSfxTable* m_sfx;
			int             m_type;
			bool            m_playing;
			bool            m_loaded;  // it had a source: the engine played or precached it
		};

		// false when the table isn't a tree as it should be: touch nothing.
		bool find_changed( contains_fn_t contains, void* context, std::vector< target_t >& targets ) const;
		void drop_sources( std::vector< target_t >& targets );

		std::size_t                     m_max_channels{ };
		void*                           m_mutex{ };
		mutex_fn_t                      m_lock{ };
		mutex_fn_t                      m_unlock{ };
		const int*                      m_active_count{ };
		const std::int16_t*             m_active_list{ };
		const sdk::channel_t*           m_channels{ };
		const sdk::sfx_table_map_t*     m_sounds{ };
		sdk::CAudioSourceCache* const*  m_cache{ };       // audiosourcecache
		sdk::CAsyncWavDataCache* const* m_wave_cache{ };  // the async wave data cache
		ModuleWatch                     m_owner;
	};

	// a sound's file in the game's layout from its name in the engine's
	// table ("*Music/A.wav", with the sound characters that pick a mixing
	// mode in front): "sound/music/a.wav". empty for a name with nothing left.
	std::string sound_file_path( const char* name );

	// the audio source type the engine's header cache rebuilds a file as:
	// 1 for a .wav, 2 for an .mp3, 0 for anything else (not rebuilt).
	int sound_source_type( const std::string& path ) noexcept;

}
