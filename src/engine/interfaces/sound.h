#pragma once

#include "engine_signatures.h"
#include "interface.h"
#include "tier1.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// IEngineSoundClient003: the client side of the engine's sound system.
	// The slot order matches the Alien Swarm SDK's IEngineSound
	// (docs/re/menu_sounds.md).
	class IEngineSound final : public Interface {
	public:
		static constexpr const char* version{ "IEngineSoundClient003" };
		static constexpr std::size_t emit_ambient_sound_slot{ 12 };

		// PITCH_NORM in the public SDK's soundflags.h.
		static constexpr int pitch_normal{ 100 };

		// plays a file under sound/ ("ui/menu_focus.wav") on the local
		// player, not placed in the world: what the stock menus' sounds are.
		// it is local to this game, never sent to a server or written into
		// a demo, and follows the game's master volume.
		void EmitAmbientSound( const char* sample, float volume, int pitch = pitch_normal, int flags = 0,
		                       float sound_time = 0.0f ) {
			call_virtual< void, const char*, float, int, int, float >( this, emit_ambient_sound_slot, sample, volume,
			                                                           pitch, flags, sound_time );
		}

		void StopAllSounds( bool clear_buffer ) {
			call_virtual< void, bool >( this, game::portal2_engine_signatures( ).engine_sound_stop_all_slot,
			                            clear_buffer );
		}

		Address EmitAmbientSoundAddress( ) const noexcept {
			return method( emit_ambient_sound_slot );
		}
	};

	// where a sound's data comes from: its header, and its data in the wave
	// data cache or streamed from the open file (docs/re/modpacks.md "Sounds").
	class CAudioSource final : public Interface {
	public:
		void CacheUnload( ) {
			call_virtual< void >( this, game::portal2_engine_signatures( ).audio_source_cache_unload_slot );
		}

		// the deleting destructor.
		void destroy( ) {
			call_virtual< void, int >( this, game::portal2_engine_signatures( ).audio_source_delete_slot, 1 );
		}
	};

	// one sound the engine knows, played or precached.
	class CSfxTable final : public Interface {
	public:
		static constexpr std::size_t    get_name_slot{ 0 };
		static constexpr std::ptrdiff_t source_offset{ 0x8 };

		const char* getname( char* buffer, int size ) {
			return call_virtual< const char*, char*, int >( this, get_name_slot, buffer, size );
		}

		// null until it is loaded.
		CAudioSource*& pSource( ) noexcept {
			return field< CAudioSource* >( source_offset );
		}
	};

	// every sound by its file name handle.
	using sfx_table_map_t = utl_map_t< void*, CSfxTable* >;

	// one of the mixer's channels.
	struct channel_t {
		std::uint8_t m_unknown_00[ 0x8 ];
		CSfxTable*   sfx;
		std::uint8_t m_unknown_0c[ 0x140 ];
	};

	static_assert( offsetof( channel_t, sfx ) == 0x8, "channel_t ABI changed" );
	static_assert( sizeof( channel_t ) == 0x14c, "channel_t ABI changed" );

	// one sound file's place in a header cache.
	struct sound_header_entry_t {
		static constexpr int unchecked{ -2 };

		int m_header_size;  // of the file its header was read from
		int m_file_size;    // of the file as it is now
		int m_header;
	};

	// the headers of many sound files, kept in one file under maps/soundcache.
	struct sound_header_cache_t {
		using entries_t = utl_map_t< void*, sound_header_entry_t >;  // by file name handle

		static constexpr int          expected_version{ 3 };
		static constexpr int          checks_size{ 1 };
		static constexpr std::uint8_t never_checks_files{ 1 << 0 };
		static constexpr std::uint8_t changed{ 1 << 3 };  // the engine writes the file at its shutdown

		void*        m_table;
		entries_t    m_entries;
		std::uint8_t m_unknown_18[ 0x2c ];
		int          m_version;
		std::uint8_t m_unknown_48[ 0x8 ];
		int          m_check;  // how a file is compared with its entry
		std::uint8_t m_flags;
	};

	static_assert( sizeof( *sound_header_cache_t::entries_t::m_memory ) == 0x18, "sound_header_entry_t ABI changed" );
	static_assert( offsetof( sound_header_cache_t, m_version ) == 0x44, "sound_header_cache_t ABI changed" );
	static_assert( offsetof( sound_header_cache_t, m_check ) == 0x50, "sound_header_cache_t ABI changed" );
	static_assert( offsetof( sound_header_cache_t, m_flags ) == 0x54, "sound_header_cache_t ABI changed" );

	// audiosourcecache: every sound file's header.
	class CAudioSourceCache final : public Interface {
	public:
		static constexpr std::size_t rebuild_cache_entry_slot{ 6 };

		// the game's own cache (_master.cache), used by every map without one of its own.
		sound_header_cache_t* master( std::ptrdiff_t offset ) noexcept {
			return field< sound_header_cache_t* >( offset );
		}

		void RebuildCacheEntry( int type, bool stream, CSfxTable* sfx ) {
			call_virtual< void, int, bool, CSfxTable* >( this, rebuild_cache_entry_slot, type, stream, sfx );
		}
	};

	// the sounds' data.
	class CAsyncWavDataCache final : public Interface {
	public:
		static constexpr std::size_t flush_slot{ 18 };

		// lets go of every unlocked entry.
		void Flush( ) {
			call_virtual< void, int >( this, flush_slot, 1 );
		}
	};

}
