#pragma once

#include "function.h"
#include "game_modules.h"
#include "global.h"
#include "interface.h"
#include "linux_build.h"
#include "tier1.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

// the engine's sounds (docs/re/modpacks.md "Sounds", docs/re/menu_sounds.md) and its mixer
// (docs/re/dialogue_mute.md).
namespace p2sr::sdk {

	// the client side of the engine's sound system. the slot order matches the Alien Swarm SDK's IEngineSound.
	class IEngineSound final : public Interface {
	public:
		static constexpr const char* version{ "IEngineSoundClient003" };

		// PITCH_NORM in the public SDK's soundflags.h.
		static constexpr int pitch_normal{ 100 };

		union {
			Virtual< void( bool clear_buffer ), 9 > StopAllSounds;

			// plays a file under sound/ ("ui/menu_focus.wav") on the local player, not placed in the world, as the
			// stock menus do. it is never sent to a server or written into a demo, and follows the game's master
			// volume.
			Virtual< void( const char* sample, float volume, int pitch, int flags, float sound_time ), 12 >
			    EmitAmbientSound;
		};
	};
	static_assert( sizeof( IEngineSound ) == 1, "nothing may stand before a Virtual" );

	// where a sound's data comes from: its header, and its data in the wave data cache or streamed from the open file.
	// GCC gives its virtual destructor two slots.
	class CAudioSource final : public Interface {
	public:
		union {
			// the destructor. with 1 it frees the memory too, which GCC's second one always does.
			Virtual< void( int flags ), 0, on_linux( 1 ) > destroy;
			Virtual< void( ), 17, on_linux( 18 ) >         CacheUnload;
		};
	};
	static_assert( sizeof( CAudioSource ) == 1, "nothing may stand before a Virtual" );

	// one sound the engine knows, played or precached.
	class CSfxTable final : public Interface {
	public:
		union {
			Virtual< const char*( char* buffer, int size ), 0 > getname;
		};

		// null until it is loaded.
		CAudioSource*& pSource( ) noexcept {
			return field< CAudioSource* >( 0x8 );
		}

		// a UI sound plays while the game is paused, when the mixer holds every other one's channel. the engine's VGUI
		// sound path marks its sounds so.
		bool ui_sound( ) noexcept {
			return ( flags( ) & ui_sound_flag ) != 0;
		}

		void mark_ui_sound( ) noexcept {
			flags( ) |= ui_sound_flag;
		}

	private:
		static constexpr std::uint8_t ui_sound_flag{ 1 << 1 };

		std::uint8_t& flags( ) noexcept {
			return field< std::uint8_t >( 0xc );
		}
	};
	static_assert( sizeof( CSfxTable ) == 1, "nothing may stand before a Virtual" );

	// finds a sound by its name, or precaches it: null while the sound system is off. it is what EmitAmbientSound calls
	// first. the name is ours.
	inline Function< Free< CSfxTable*( const char* name ) > > FindOrPrecacheSound{
	    engine,
	    "55 8B EC 83 EC 68 0F 57 C0 F3 0F 10 4D 18 0F 2E C8 9F F3 0F 11 45 FC F6 C4 44 7B 17 E8 ? ? ? ? F3 0F 10 45 18 "
	    "F3 0F 5C 80 ? ? ? ? F3 0F 11 45 FC 8B 45 08 56 50 [E8 ? ? ? ?]",
	    on_linux( "83 EC 7C 66 0F EF C9 F3 0F 10 84 24 94 00 00 00 0F 2E C1 0F 8A ? ? ? ? 0F 2F C1 0F 85 ? ? ? ? F3 0F "
	              "11 84 24 94 00 00 00 83 EC 0C FF B4 24 90 00 00 00 [E8 ? ? ? ?]" ) };

	// -- the loaded sounds --

	// every sound by its file name handle. the code is the map load's purge of the sounds the new map doesn't use. the
	// name is ours.
	using sfx_table_map_t = CUtlMap< void*, CSfxTable* >;
	inline constexpr Global< sfx_table_map_t > g_SfxTables{
	    engine,
	    "55 8B EC 81 EC 08 01 00 00 8B 0D ? ? ? ? 8B 01 8B 50 50 57 FF D2 C1 E8 03 24 01 B9 [? ? ? ?] 88 45 FF E8",
	    on_linux( "55 57 56 53 81 EC 28 01 00 00 A1 ? ? ? ? 8B 10 50 FF 52 50 C7 04 24 [? ? ? ?] 83 E0 08 89 C7 E8" ) };

	// one sound file's place in a header cache.
	struct sound_header_entry_t {
		static constexpr int unchecked{ -2 };

		int m_header_size;  // of the file its header was read from
		int m_file_size;    // of the file as it is now
		int m_header;
	};

	// the headers of many sound files, kept in one file under maps/soundcache.
	struct sound_header_cache_t {
		using entries_t = CUtlMap< void*, sound_header_entry_t >;  // by file name handle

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

	static_assert( sizeof( *sound_header_cache_t::entries_t::m_pMemory ) == 0x18, "sound_header_entry_t ABI changed" );
	static_assert( offsetof( sound_header_cache_t, m_version ) == 0x44, "sound_header_cache_t ABI changed" );
	static_assert( offsetof( sound_header_cache_t, m_check ) == 0x50, "sound_header_cache_t ABI changed" );
	static_assert( offsetof( sound_header_cache_t, m_flags ) == 0x54, "sound_header_cache_t ABI changed" );

	// every sound file's header.
	class CAudioSourceCache final : public Interface {
	public:
		// GetInfo, where it picks the map's cache or the game's own one, _master.cache. 1 is where the object has the
		// latter.
		static constexpr Signature PickCache{ engine, "8B 46 48 83 C4 10 85 C0 74 04 8B F0 EB 03 8B 76 [1: 44]",
		                                      on_linux( "8B 73 [1: 44] 85 F6 75 A4 8B 95 D4 FC FF FF 31 DB 85 D2 74 "
		                                                "DE" ) };

		union {
			// reads the header again. it goes into the map's cache while a map is loaded.
			Virtual< void( int type, bool stream, CSfxTable* sfx ), 6 > RebuildCacheEntry;
		};

		// the game's own cache, used by every map without one of its own.
		sound_header_cache_t* master( std::ptrdiff_t offset ) noexcept {
			return field< sound_header_cache_t* >( offset );
		}
	};
	static_assert( sizeof( CAudioSourceCache ) == 1, "nothing may stand before a Virtual" );

	// where the sound system starts it.
	inline constexpr Global< CAudioSourceCache* > audiosourcecache{
	    engine, "68 ? ? ? ? E8 ? ? ? ? 8B 0D [? ? ? ?] 8B 15 ? ? ? ? 8B 01 8B 00 83 C4 0C C1 EA 02 52 FF D0 C3",
	    on_linux( "E8 ? ? ? ? 83 C4 0C 6A 00 68 ? ? ? ? 68 ? ? ? ? E8 ? ? ? ? 8B 15 [? ? ? ?] 58 A1 ? ? ? ? 59 8B 0A "
	              "C1 E8 02 50 52 FF" ) };

	// the sounds' data.
	class CAsyncWavDataCache final : public Interface {
	public:
		union {
			// lets go of every unlocked entry. the name is ours.
			Virtual< void( int unknown ), 18 > Flush;
		};
	};
	static_assert( sizeof( CAsyncWavDataCache ) == 1, "nothing may stand before a Virtual" );

	// the end of the map load's purge, which flushes it. the name is ours.
	inline constexpr Global< CAsyncWavDataCache* > g_WaveDataCache{
	    engine, "5E 8B 0D [? ? ? ?] 8B 01 8B 50 48 6A 01 FF D2 5F 8B E5 5D C3",
	    on_linux( "A1 [? ? ? ?] 83 EC 08 8B 10 6A 01 50 FF 52 48 81 C4 2C 01 00 00 5B 5E 5F 5D C3" ) };

	// -- the mixer --

	inline constexpr std::size_t max_channels{ 128 };

	// one of the mixer's channels.
	struct channel_t {
		static constexpr std::size_t volume_count{ 24 };
		static constexpr std::size_t mixgroup_count{ 8 };

		std::uint8_t m_unknown_00[ 0x8 ];
		CSfxTable*   sfx;  // null while the channel is free
		std::uint8_t m_unknown_0c[ 0xc ];
		float        m_volumes[ volume_count ];  // what the mixer paints with: the targets, then the current ones
		std::uint8_t m_unknown_78[ 0x44 ];
		std::int32_t m_mixgroups[ mixgroup_count ];  // their ids, -1 for none
		std::uint8_t m_unknown_dc[ 0x4 ];
		float        m_final_volume;  // what the duck update sums
		std::uint8_t m_unknown_e4[ 0x68 ];
	};

	static_assert( offsetof( channel_t, sfx ) == 0x8, "channel_t ABI changed" );
	static_assert( offsetof( channel_t, m_volumes ) == 0x18, "channel_t ABI changed" );
	static_assert( offsetof( channel_t, m_mixgroups ) == 0xbc, "channel_t ABI changed" );
	static_assert( offsetof( channel_t, m_final_volume ) == 0xe0, "channel_t ABI changed" );
	static_assert( sizeof( channel_t ) == 0x14c, "channel_t ABI changed" );

	// some of the channels, by their index: as many as it says.
	struct channel_indices_t {
		int          m_count;
		std::int16_t m_indices[ max_channels ];
	};

	// its code names the mixer's globals.
	inline constexpr Signature S_StopAllSounds{
	    engine,
	    "55 8B EC 81 EC 8C 02 00 00 B9 ? ? ? ? FF 15 ? ? ? ? 8B 0D ? ? ? ? 85 C9 0F 84 ? ? ? ? 8B 01 8B 50 04 FF D2 84 "
	    "C0 0F 84 ? ? ? ? 68 ? ? ? ? 6A 01 C7 05 ? ? ? ? 40 00 00 00 FF 15 ? ? ? ? A1 ? ? ? ? 83 C4 08 89 85 78 FE FF "
	    "FF 85 C0 74 17 03 C0 50 8D 8D 7C FE FF FF 68 ? ? ? ? 51 E8 ? ? ? ? 83 C4 0C 80 4D FC 1F 57 33 FF 39 BD 78 FE "
	    "FF FF 7E 63 53 56 0F BF B4 7D 7C FE FF FF 69 F6 4C 01 00 00 81 C6 ? ? ? ? 8B 4E 08",
	    on_linux( "55 89 E5 57 56 53 81 EC B8 02 00 00 8B 45 08 68 ? ? ? ? 89 85 50 FD FF FF E8 ? ? ? ? A1 ? ? ? ? 83 "
	              "C4 10 85 C0 74 0D 8B 10 8B 52 08 81 FA ? ? ? ? 75 18 83 EC 0C 68 ? ? ? ? E8 ? ? ? ? 83 C4 10 8D 65 "
	              "F4 5B 5E 5F 5D C3 83 EC 0C 50 FF D2 83 C4 10 84 C0 74 DB C7 05 ? ? ? ? 40 00 00 00 83 EC 08 68 ? ? "
	              "? ? 6A 01 E8 ? ? ? ? A1 ? ? ? ? 83 C4 10" ) };

	// where it names them, from its start. two are too far into GCC's for the signature's marks.
	struct mixer_globals_t {
		std::ptrdiff_t m_mutex;           // a CThreadMutex
		std::ptrdiff_t m_active;          // how many channels play, an int
		std::ptrdiff_t m_active_indices;  // which: std::int16_t[ max_channels ]
		std::ptrdiff_t m_channels;        // all of them: channel_t[ max_channels ]
	};

	inline constexpr mixer_globals_t mixer_globals = os::linux_build ? mixer_globals_t{ 0x10, 0x77, 0x1c6, 0x129 }
	                                                                 : mixer_globals_t{ 0x0a, 0x49, 0x64, 0x92 };

	// both are called with the mixer's mutex held, and the names are ours. MIX_PaintChannels calls the first for each
	// kind and rate of channel, up to that sample.
	inline Function< Free< void( const channel_indices_t* list, std::int64_t end, int kind, int rate, int divisor ) > >
	    PaintChannelList{
	        engine,
	        "55 8B EC 83 EC 10 | B8 44 AC 00 00 99 F7 7D 1C 8B 4D 0C 2B 0D ? ? ? ? 56 8B 75 10 1B 35 ? ? ? ? 99 52 50 "
	        "56 51 E8",
	        on_linux( "55 89 E5 57 56 53 83 EC 2C | A1 ? ? ? ? F3 0F 7E 45 0C 89 45 CC 85 C0 0F 85 ? ? ? ? F3 0F 7E 0D "
	                  "? ? ? ? B8 44 AC 00 00 99 F7 7D 1C" ) };

	// what the mix groups' ducking and layers follow: it sums each group's channels.
	inline Function< Free< void( ) > > UpdateDucking{
	    engine, "55 8B EC A1 ? ? ? ? | 81 EC 98 01 00 00 83 78 30 00 0F 85",
	    on_linux( "A1 ? ? ? ? 8B 40 30 | 85 C0 0F 85 ? ? ? ? 55 57 56 53 81 EC B8 01 00 00" ) };

	// a mix group's id by its name, -1 when there is none. it is what S_GetMixGroupIndex calls, without its warning.
	// the name is ours.
	inline Function< Free< int( const char* name ) > > FindMixGroup{
	    engine, "55 8B EC 56 8B 75 08 56 [E8 ? ? ? ?] 83 C4 04 83 F8 7F 76 ? 56 68",
	    on_linux( "53 83 EC 14 8B 5C 24 1C 53 [E8 ? ? ? ?] 83 C4 10 83 F8 7F 77 ? 83 C4 08 5B C3" ) };

}
