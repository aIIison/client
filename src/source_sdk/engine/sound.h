#pragma once

#include "function.h"
#include "game_modules.h"
#include "global.h"
#include "interface.h"
#include "linux_build.h"
#include "tier1/utl_containers.h"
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

		static constexpr int PITCH_NORM{ 100 };

		union {
			Virtual< bool( const char* sample ), 3 >  IsLoopingSound;
			Virtual< float( const char* sample ), 4 > GetSoundDuration;
			Virtual< void( bool clear_buffer ), 9 >   StopAllSounds;

			// plays a file under sound/ ("ui/menu_focus.wav") on the local player, not placed in the world, as the
			// stock menus do. it is never sent to a server or written into a demo, and follows the game's master
			// volume.
			Virtual< void( const char* sample, float volume, int pitch, int flags, float sound_time ), 12 > EmitAmbientSound;

			// each sound that starts gets the next number.
			Virtual< int( ), 14 >                            GetGuidForLastSoundEmitted;
			Virtual< void( int guid, bool force_sync ), 16 > StopSoundByGuid;
		};
	};
	static_assert( sizeof( IEngineSound ) == 1, "nothing may stand before a Virtual" );

	// where a sound's data comes from: its header, and its data in the wave data cache or streamed from the open file.
	// GCC gives its virtual destructor two slots.
	class CAudioSource final : public Interface {
	public:
		union {
			// the destructor. with 1 it frees the memory too, which GCC's second one always does.
			Virtual< void( int flags ), 0, 1 > destroy;
			Virtual< void( ), 17, 18 >         CacheUnload;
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
	    "FC 8B 45 08 56 50 [E8 ? ? ? ?]",
	    "0C FF B4 24 90 00 00 00 [E8 ? ? ? ?]",
	};

	// -- the loaded sounds --

	// every sound by its file name handle. the code is the map load's purge of the sounds the new map doesn't use. the
	// name is ours.
	using sfx_table_map_t = CUtlMap< void*, CSfxTable* >;
	inline constexpr Global< sfx_table_map_t > g_SfxTables{
	    engine,
	    "E8 03 24 01 B9 [? ? ? ?]",
	    "FF 52 50 C7 04 24 [? ? ? ?] 83",
	};

	// the headers of many sound files, kept in one file under maps/soundcache.
	struct CUtlCachedFileData {
		// what an entry has of its file, by the file's name handle: its size when the header was read, and as it is now.
		struct ElementType_t {
			int fileinfo;
			int diskfileinfo;
			int dataIndex;
		};

		using elements_t = CUtlMap< void*, ElementType_t >;

		static constexpr int UTL_CACHED_FILE_DATA_UNDEFINED_DISKINFO{ -2 };  // for a diskfileinfo
		static constexpr int UTL_CACHED_FILE_USE_FILESIZE{ 1 };              // for the m_fileCheckType

		// the version we know. the name is ours.
		static constexpr int expected_version{ 3 };

		void*        m_pTable;
		elements_t   m_Elements;
		std::uint8_t m_unknown_18[ 0x2c ];
		int          m_nVersion;
		std::uint8_t m_unknown_48[ 0x8 ];
		int          m_fileCheckType;  // how a file is compared with its entry

		std::uint8_t m_bNeverCheckDisk : 1;
		std::uint8_t m_bReadOnly       : 1;
		std::uint8_t m_bSaveManifest   : 1;
		std::uint8_t m_bDirty          : 1;  // the engine writes the file at its shutdown
		std::uint8_t m_bInitialized    : 1;
	};

	static_assert( sizeof( *CUtlCachedFileData::elements_t::m_pMemory ) == 0x18, "ElementType_t ABI changed" );
	static_assert( offsetof( CUtlCachedFileData, m_nVersion ) == 0x44, "CUtlCachedFileData ABI changed" );
	static_assert( offsetof( CUtlCachedFileData, m_fileCheckType ) == 0x50, "CUtlCachedFileData ABI changed" );
	static_assert( sizeof( CUtlCachedFileData ) == 0x58, "CUtlCachedFileData ABI changed" );

	// every sound file's header.
	class CAudioSourceCache final : public Interface {
	public:
		// GetInfo, where it picks the map's cache or the game's own one, _master.cache. 1 is where the object has the
		// latter.
		static constexpr Signature PickCache{
		    engine,
		    "F0 EB 03 8B 76 [1: 44]",
		    "73 [1: 44] 85 F6 75 A4",
		};

		union {
			// reads the header again. it goes into the map's cache while a map is loaded.
			Virtual< void( int type, bool stream, CSfxTable* sfx ), 6 > RebuildCacheEntry;
		};

		// the game's own cache, used by every map without one of its own.
		CUtlCachedFileData* master( std::ptrdiff_t offset ) noexcept {
			return field< CUtlCachedFileData* >( offset );
		}
	};
	static_assert( sizeof( CAudioSourceCache ) == 1, "nothing may stand before a Virtual" );

	// where the sound system starts it.
	inline constexpr Global< CAudioSourceCache* > audiosourcecache{
	    engine,
	    "0D [? ? ? ?] 8B 15 ? ? ? ? 8B 01 8B 00 83",
	    "C4 0C 6A 00 68 ? ? ? ? 68 ? ? ? ? E8 ? ? ? ? 8B 15 [? ? ? ?]",
	};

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
	    engine,
	    "[? ? ? ?] 8B 01 8B 50 48 6A 01",
	    "[? ? ? ?] 83 EC 08 8B 10 6A 01 50 FF 52 48",
	};

	// -- the mixer --

	inline constexpr std::size_t max_channels{ 128 };

	// its clock, whatever the rate of a sound, and how many mix groups a script can have. the names are ours.
	inline constexpr std::int64_t mixer_rate{ 44100 };
	inline constexpr int          max_mixgroups{ 128 };

	// one of the mixer's channels.
	struct channel_t {
		static constexpr std::size_t volume_count{ 24 };
		static constexpr std::size_t mixgroup_count{ 8 };

		int          guid;  // the number of its sound
		std::uint8_t m_unknown_04[ 0x4 ];
		CSfxTable*   sfx;  // null while the channel is free
		std::uint8_t m_unknown_0c[ 0xc ];
		float        m_volumes[ volume_count ];  // what the mixer paints with: the targets, then the current ones
		std::uint8_t m_unknown_78[ 0x44 ];
		std::int32_t m_mixgroups[ mixgroup_count ];  // their ids, -1 for none
		std::uint8_t m_unknown_dc[ 0x4 ];
		float        m_final_volume;  // what the duck update sums
		std::uint8_t m_unknown_e4[ 0x68 ];
	};

	static_assert( offsetof( channel_t, guid ) == 0x0, "channel_t ABI changed" );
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
	static_assert( offsetof( channel_indices_t, m_indices ) == 4, "channel_indices_t ABI changed" );

	// its code names the mixer's globals. the names of the functions below it are ours.
	inline constexpr Signature S_StopAllSounds{
	    engine,
	    "55 8B EC 81 EC 8C 02 00 00 B9 ? ? ? ? FF 15 ? ? ? ? 8B",
	    "55 89 E5 57 56 53 81 EC B8 02",
	};

	// where each is, by where the function starts: it names them, two too far into GCC's for the signature's marks.
	inline Address mixer_mutex( Address stop_all_sounds ) noexcept {
		return stop_all_sounds.operand( os::linux_build ? 0x10 : 0x0a );  // a CThreadMutex
	}

	inline Address active_channel_count( Address stop_all_sounds ) noexcept {
		return stop_all_sounds.operand( os::linux_build ? 0x77 : 0x49 );  // an int
	}

	inline Address active_channel_indices( Address stop_all_sounds ) noexcept {
		return stop_all_sounds.operand( os::linux_build ? 0x1c6 : 0x64 );  // std::int16_t[ max_channels ]
	}

	inline Address mixer_channels( Address stop_all_sounds ) noexcept {
		return stop_all_sounds.operand( os::linux_build ? 0x129 : 0x92 );  // channel_t[ max_channels ]
	}

	// both are called with the mixer's mutex held, and the names are ours. MIX_PaintChannels calls the first for each
	// kind and rate of channel, up to that sample.
	inline Function< Free< void( const channel_indices_t* list, std::int64_t end, int kind, int rate, int divisor ) > > PaintChannelList{
	    engine,
	    "55 8B EC 83 EC 10 | B8 44",
	    "55 89 E5 57 56 53 83 EC 2C | A1 ? ? ? ? F3",
	};

	// what the mix groups' ducking and layers follow: it sums each group's channels.
	inline Function< Free< void( ) > > UpdateDucking{
	    engine,
	    "55 8B EC A1 ? ? ? ? | 81 EC 98",
	    "A1 ? ? ? ? 8B 40 30 | 85 C0 0F 85 ? ? ? ? 55",
	};

	// a mix group's id by its name, -1 when there is none. it is what S_GetMixGroupIndex calls, without its warning.
	// the name is ours.
	inline Function< Free< int( const char* name ) > > FindMixGroup{
	    engine,
	    "75 08 56 [E8 ? ? ? ?] 83 C4 04 83",
	    "1C 53 [E8 ? ? ? ?] 83 C4 10 83 F8 7F",
	};

}
