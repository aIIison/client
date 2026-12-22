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

	// audiosourcecache: every sound file's header.
	class CAudioSourceCache final : public Interface {
	public:
		static constexpr std::size_t rebuild_cache_entry_slot{ 6 };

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
