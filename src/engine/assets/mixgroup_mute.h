#pragma once

#include "abi.h"
#include "address.h"
#include "detour.h"
#include "engine_signatures.h"
#include "module.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace p2sr {

	// a set of the mixer's mix group ids (0 to 127, as S_GetMixGroupIndex
	// gives them).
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

	// where a channel_t keeps what the mute reads and writes (the
	// signatures' channel_* fields, docs/re/dialogue_mute.md).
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

	// the floats a mute took off some channels for one engine call, to put
	// back right after it. no allocation: room for every channel.
	class SilencedChannels {
	public:
		static constexpr std::size_t max_channels{ 128 };
		static constexpr std::size_t max_values{ 24 };

		// for each channel the indices name (index_count int16 indices into
		// channels, channel_count of them) that is playing and in set: keep
		// the count floats at offset, then zero them. returns how many
		// channels it silenced; an index out of range is skipped.
		std::size_t silence( std::uint8_t* channels, std::size_t channel_count, const std::int16_t* indices,
		                     int index_count, const channel_layout_t& layout, const MixgroupSet& set,
		                     std::ptrdiff_t offset, std::size_t count ) noexcept;

		// put the floats back into every channel still playing the sound it
		// played at silence( ); a channel the engine freed meanwhile is left
		// as the engine left it.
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

	// mutes chosen mix groups at the mixer (dialogue_mute, #1060,
	// docs/re/dialogue_mute.md). while on, two engine functions are
	// detoured, both called with the mixer's mutex held:
	//   - the paint of one channel list: every listed channel in a muted
	//     group has its volumes zeroed for the call and put back after it,
	//     so the mixer paints it at no volume. it still runs through the
	//     mixer, so its sound plays on in silence and is where it would be
	//     when the row goes off, and everything else that reads the
	//     channel (the scene, captions, the low-volume check that would
	//     free a quiet channel, the game's active sounds list) sees the
	//     volumes the engine computed.
	//   - the duck and layer trigger update: the same channels' summed
	//     volume reads 0 for the call, so they duck nothing and trigger no
	//     mix layer. other groups' triggers work as before.
	// off, the detours come out and nothing runs.
	class MixgroupMute {
	public:
		MixgroupMute( ) = default;
		~MixgroupMute( );
		MixgroupMute( const MixgroupMute& )            = delete;
		MixgroupMute& operator=( const MixgroupMute& ) = delete;

		// finds the functions, the channels and the mutex; detours nothing
		// until set_enabled( true ). false when a signature isn't on this
		// OS or doesn't match.
		bool install( const Module& engine, const game::engine_signatures_t& signatures );
		void remove( );

		// the groups to mute, by name (names must outlive this object):
		// looked up when the row goes on, and again while none was found.
		void set_groups( const char* const* names, std::size_t count ) noexcept;

		// on detours both functions, off takes the detours out; both with
		// the mixer's mutex held, so no paint runs half patched.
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
		using mutex_fn_t      = void( P2SR_THISCALL* )( void* mutex );

		static void P2SR_CDECL MixChannels( void* list, std::uint32_t end_low, std::int32_t end_high, int kind,
		                                    int rate, int divisor );
		static void P2SR_CDECL DuckUpdate( );

		// looks the group names up; mixer mutex held.
		void resolve_groups( ) noexcept;
		// resolve_groups now and then while none was found (a mod without
		// these groups looks them up rarely); mixer mutex held.
		bool has_groups( ) noexcept;
		void remove_detours( );

		static MixgroupMute*            m_instance;
		static std::atomic< mix_fn_t >  m_mix_original;
		static std::atomic< duck_fn_t > m_duck_original;

		Address                      m_mix_function;
		Address                      m_duck_function;
		std::size_t                  m_mix_prologue{ };
		std::size_t                  m_duck_prologue{ };
		find_group_fn_t              m_find_group{ };
		void*                        m_mutex{ };
		mutex_fn_t                   m_lock{ };
		mutex_fn_t                   m_unlock{ };
		std::uint8_t*                m_channels{ };
		std::size_t                  m_channel_count{ };
		const int*                   m_active_count{ };
		const std::int16_t*          m_active_list{ };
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
