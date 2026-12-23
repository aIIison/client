#pragma once

#include "abi.h"
#include "address.h"
#include "detour.h"
#include "engine_signatures.h"
#include "module.h"
#include "sound_mixer.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// a set of the mixer's mix group ids (0 to 127, as S_GetMixGroupIndex gives them).
	class MixgroupSet {
	public:
		static constexpr int capacity{ 128 };

		void clear( ) noexcept {
			m_bits = { };
		}

		// ids outside 0 to 127 are ignored.
		void add( int id ) noexcept;
		bool contains( int id ) const noexcept;
		bool empty( ) const noexcept;

	private:
		std::array< std::uint32_t, capacity / 32 > m_bits{ };
	};

	// where a channel_t keeps what the mute reads and writes (the signatures' channel_* fields,
	// docs/re/dialogue_mute.md).
	struct channel_layout_t {
		std::size_t    m_size{ };     // one channel_t
		std::ptrdiff_t m_sfx{ };      // its CSfxTable*, null while free
		std::ptrdiff_t m_volumes{ };  // the floats the mixer paints with
		std::size_t    m_volume_count{ };
		std::ptrdiff_t m_mixgroups{ };  // its mix group ids, -1 for none
		std::size_t    m_mixgroup_count{ };
		std::ptrdiff_t m_duck_volume{ };  // the float the duck update sums
	};

	// whether one of the channel's mix groups is in set.
	bool channel_in_groups( const std::uint8_t* channel, const channel_layout_t& layout,
	                        const MixgroupSet& set ) noexcept;

	// some of the mixer's channels: those that m_indices name, out of all of them.
	struct channel_list_t {
		std::uint8_t*       m_channels{ };
		std::size_t         m_channel_count{ };
		const std::int16_t* m_indices{ };
		int                 m_index_count{ };
	};

	// the floats a mute took off some channels for one engine call, to put back right after it. it has room for every
	// channel, so it allocates nothing.
	class SilencedChannels {
	public:
		static constexpr std::size_t max_channels{ 128 };
		static constexpr std::size_t max_values{ 24 };

		// for each channel of list that is playing and in set: keeps the count floats at offset, then zeroes them. returns
		// how many channels it silenced. an index out of range is skipped.
		std::size_t silence( const channel_list_t& list, const channel_layout_t& layout, const MixgroupSet& set,
		                     std::ptrdiff_t offset, std::size_t count ) noexcept;

		// puts the floats back into every channel that still plays the sound it played at silence( ). a channel the engine
		// freed meanwhile is left as the engine left it.
		void restore( const channel_layout_t& layout ) noexcept;

	private:
		struct entry_t {
			std::uint8_t*                   m_channel;
			const void*                     m_sfx;
			std::array< float, max_values > m_values;
		};

		std::array< entry_t, max_channels > m_entries{ };
		std::size_t                         m_count{ };
		std::ptrdiff_t                      m_offset{ };
		std::size_t                         m_values{ };
	};

	// mutes chosen mix groups at the mixer (dialogue_mute, docs/re/dialogue_mute.md). while it is on, two engine functions
	// are detoured, both called with the mixer's mutex held. off, the detours come out and nothing runs.
	class MixgroupMute {
	public:
		MixgroupMute( ) = default;
		~MixgroupMute( );
		MixgroupMute( const MixgroupMute& )            = delete;
		MixgroupMute& operator=( const MixgroupMute& ) = delete;

		// finds the functions, the channels and the mutex, and detours nothing until set_enabled( true ). false when a
		// signature isn't on this OS or doesn't match.
		bool install( const Module& engine, const game::engine_signatures_t& signatures );
		void remove( );

		// the groups to mute, by name; the names must outlive this object. they are looked up when the mute goes on, and
		// again while none was found.
		void set_groups( const char* const* names, std::size_t count ) noexcept;

		// on detours both functions, off takes the detours out. both happen with the mixer's mutex held, so no paint runs
		// half patched.
		void set_enabled( bool enabled );

		bool installed( ) const noexcept {
			return static_cast< bool >( m_mix_function );
		}

		bool enabled( ) const noexcept {
			return m_mix.installed( );
		}

		// channel paints the mute silenced since install.
		std::uint64_t silenced_count( ) const noexcept {
			return m_silenced.load( std::memory_order_relaxed );
		}

	private:
		using mix_fn_t        = void( P2SR_CDECL* )( void* list, std::uint32_t end_low, std::int32_t end_high, int kind,
                                              int rate, int divisor );
		using duck_fn_t       = void( P2SR_CDECL* )( );
		using find_group_fn_t = int( P2SR_CDECL* )( const char* name );

		// the paint of one channel list. every listed channel in a muted group has its volumes zeroed for the call and put
		// back after it. it still runs through the mixer, so its sound plays on in silence and is where it would be when the
		// mute goes off. everything else that reads the channel (the scene, captions, the check that frees a quiet channel,
		// the game's active sounds list) sees the volumes the engine computed.
		static void P2SR_CDECL MixChannels( void* list, std::uint32_t end_low, std::int32_t end_high, int kind,
		                                    int rate, int divisor );

		// the update of the duck and layer triggers. the same channels' summed volume reads 0 for the call, so they duck
		// nothing and trigger no mix layer; other groups' triggers work as before.
		static void P2SR_CDECL DuckUpdate( );

		// these run with the mixer's mutex held.

		// looks the group names up.
		void resolve_groups( ) noexcept;

		// whether there is a group to mute. while there is none it looks them up now and then, rarely, because a mod may
		// not have them at all.
		bool any_groups( ) noexcept;

		// all the mixer's channels, with no indices yet.
		channel_list_t channels( ) const noexcept;

		void install_detours( );
		void remove_detours( );

		static MixgroupMute*            m_instance;
		static std::atomic< mix_fn_t >  m_mix_original;
		static std::atomic< duck_fn_t > m_duck_original;

		Address                      m_mix_function;
		Address                      m_duck_function;
		std::size_t                  m_mix_prologue{ };
		std::size_t                  m_duck_prologue{ };
		find_group_fn_t              m_find_group{ };
		sound_mixer_t                m_mixer{ };
		channel_layout_t             m_layout{ };
		const char* const*           m_names{ };
		std::size_t                  m_name_count{ };
		MixgroupSet                  m_groups;
		std::uint32_t                m_retry{ };
		SilencedChannels             m_silenced_mix;
		SilencedChannels             m_silenced_duck;
		Detour                       m_mix;
		Detour                       m_duck;
		std::atomic< std::uint64_t > m_silenced{ };
	};

}
