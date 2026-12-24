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

	// where a channel_t and its CSfxTable keep what the mute reads and writes (the signatures' channel_* and sfx_*
	// fields, docs/re/dialogue_mute.md).
	struct channel_layout_t {
		std::size_t    m_size{ };     // one channel_t
		std::ptrdiff_t m_sfx{ };      // its CSfxTable*, null while free
		std::ptrdiff_t m_volumes{ };  // the floats the mixer paints with
		std::size_t    m_volume_count{ };
		std::ptrdiff_t m_mixgroups{ };  // its mix group ids, -1 for none
		std::size_t    m_mixgroup_count{ };
		std::ptrdiff_t m_duck_volume{ };  // the float the duck update sums
		std::ptrdiff_t m_sfx_flags{ };    // of its CSfxTable
		std::uint8_t   m_ui_sound{ };     // the flag of a menu's sound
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

	// what is heard of the game.
	struct heard_t {
		MixgroupSet m_silent;        // nothing of a channel in one of these groups
		float       m_rest{ 1.0f };  // the share of every other one's volume; a menu's sounds keep all of theirs
	};

	// the share of its volume that a playing channel keeps, 0 to 1.
	float heard_share( const std::uint8_t* channel, const channel_layout_t& layout, const heard_t& heard ) noexcept;

	// the floats a mute lowered in some channels for one engine call, to put back right after it. it has room for every
	// channel, so it allocates nothing.
	class LoweredChannels {
	public:
		static constexpr std::size_t max_channels{ 128 };
		static constexpr std::size_t max_values{ 24 };

		// for each channel of list that plays and isn't heard in full: keeps the count floats at offset, then lowers
		// them. returns how many channels it silenced. an index out of range is skipped.
		std::size_t lower( const channel_list_t& list, const channel_layout_t& layout, const heard_t& heard,
		                   std::ptrdiff_t offset, std::size_t count ) noexcept;

		// puts the floats back into every channel that still plays the sound it played at lower( ). a channel the
		// engine freed meanwhile is left as the engine left it.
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

	// what is heard of the game while the client rushes it: soon nothing, and a little slower everything again. it goes
	// all the way out before it comes back, however short the rush was: what started in it plays from its end on.
	class RushFade {
	public:
		void begin( ) noexcept;
		void end( ) noexcept;

		// the share of the volume for the sound up to that sample of the mixer's.
		float advance( std::int64_t sample ) noexcept;

		float share( ) const noexcept {
			return m_share;
		}

		// nothing rushes, and everything is heard again.
		bool over( ) const noexcept {
			return !m_rushes && !m_goes_out && m_share >= 1.0f;
		}

	private:
		static constexpr std::int64_t no_sample{ -1 };

		float        m_share{ 1.0f };
		std::int64_t m_sample{ no_sample };  // the last one it went up to
		bool         m_rushes{ };
		bool         m_goes_out{ };
	};

	// mutes the game at the engine's mixer (docs/re/dialogue_mute.md): chosen mix groups (dialogue_mute), and all but
	// the menus' sounds while the client rushes the game (Rush). neither ends the other. while one is on, two engine
	// functions are detoured, both called with the mixer's mutex held; otherwise nothing of it runs.
	class MixerMute {
	public:
		MixerMute( ) = default;
		~MixerMute( );
		MixerMute( const MixerMute& )            = delete;
		MixerMute& operator=( const MixerMute& ) = delete;

		// finds the functions, the channels and the mutex, and detours nothing yet. false when a signature isn't on
		// this OS or doesn't match.
		bool install( const Module& engine, const game::engine_signatures_t& signatures );
		void remove( );

		// the groups to mute, by name; the names must outlive this object. they are looked up when their mute goes on,
		// and again while none was found.
		void set_groups( const char* const* names, std::size_t count ) noexcept;
		void mute_groups( bool muted );

		// the client rushes the game from now on, or no longer does: the sound comes back smoothly.
		void mute_rush( bool rushes );

		// each frame, on the thread that mutes: true once, when the sound is back after a rush.
		bool sound_came_back( );

		bool installed( ) const noexcept {
			return static_cast< bool >( m_mix_function );
		}

		bool groups_muted( ) const noexcept {
			return m_groups_muted && m_mix.installed( );
		}

		// channel paints silenced since install.
		std::uint64_t silenced_count( ) const noexcept {
			return m_silenced.load( std::memory_order_relaxed );
		}

	private:
		using mix_fn_t        = void( P2SR_CDECL* )( void* list, std::uint32_t end_low, std::int32_t end_high, int kind,
                                              int rate, int divisor );
		using duck_fn_t       = void( P2SR_CDECL* )( );
		using find_group_fn_t = int( P2SR_CDECL* )( const char* name );

		// the paint of one channel list. a listed channel has its volumes lowered for the call and put back after it,
		// so its sound plays on in silence and is where it would be when the mute goes off. everything else that reads
		// the channel sees the volumes the engine computed.
		static void P2SR_CDECL MixChannels( void* list, std::uint32_t end_low, std::int32_t end_high, int kind,
		                                    int rate, int divisor );

		// the update of the duck and layer triggers. the same channels' summed volume is lowered for the call, so what
		// isn't heard ducks nothing and triggers no mix layer; other channels' triggers work as before.
		static void P2SR_CDECL DuckUpdate( );

		// these run with the mixer's mutex held.

		// looks the group names up; none while their mute is off.
		void resolve_groups( ) noexcept;

		// while no group was found it looks them up now and then, rarely, because a mod may not have them at all.
		void retry_groups( ) noexcept;

		// all the mixer's channels, with no indices yet.
		channel_list_t channels( ) const noexcept;

		// lower the volumes of a paint's channels, up to that sample, and the one the duck update sums. the first says
		// how many channels it silenced.
		std::size_t lower_painted( const void* list, std::int64_t end ) noexcept;
		void        lower_summed( ) noexcept;

		// puts the detours in while something is muted, and takes them out otherwise.
		void follow( );
		void install_detours( );
		void remove_detours( );

		static MixerMute*               m_instance;
		static std::atomic< mix_fn_t >  m_mix_original;
		static std::atomic< duck_fn_t > m_duck_original;

		Address            m_mix_function;
		Address            m_duck_function;
		std::size_t        m_mix_prologue{ };
		std::size_t        m_duck_prologue{ };
		find_group_fn_t    m_find_group{ };
		sound_mixer_t      m_mixer{ };
		channel_layout_t   m_layout{ };
		const char* const* m_names{ };
		std::size_t        m_name_count{ };
		std::uint32_t      m_retry{ };
		bool               m_groups_muted{ };
		bool               m_rushes{ };
		bool               m_rush_fades{ };  // from a rush's begin until its sound is back

		// what the two functions go by, with the mutex held.
		heard_t         m_heard;
		RushFade        m_fade;
		LoweredChannels m_mix_volumes;
		LoweredChannels m_duck_volumes;

		Detour                       m_mix;
		Detour                       m_duck;
		std::atomic< std::uint64_t > m_silenced{ };
		std::atomic_bool             m_back{ };  // the paint got to the end of m_fade
	};

}
