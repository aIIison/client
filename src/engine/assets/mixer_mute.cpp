#include "mixer_mute.h"

#include "interfaces/sound.h"

#include <algorithm>
#include <cstring>

namespace p2sr {

	namespace {
		// the mixer's channel list (MIX_PaintChannels' own): an int count, then int16 channel indices.
		constexpr std::ptrdiff_t mix_list_indices{ 4 };

		// how many calls pass between two lookups while no group was found.
		constexpr std::uint32_t retry_interval{ 512 };

		// the mixer's clock, whatever the rate of a sound.
		constexpr std::int64_t samples_per_second{ 44100 };

		// a rush's sound, from all of it to none and back. the mixer paints it in pieces of about a thousand samples.
		constexpr float        out_seconds{ 0.04f };
		constexpr float        back_seconds{ 0.3f };
		constexpr std::int64_t piece_samples{ 1024 };

		template < typename t >
		t read( const std::uint8_t* at ) noexcept {
			t value;
			std::memcpy( &value, at, sizeof( value ) );

			return value;
		}
	}

	void MixgroupSet::add( int id ) noexcept {
		if( id >= 0 && id < capacity )
			m_bits[ static_cast< std::size_t >( id ) / 32 ] |= 1u << ( id % 32 );
	}

	bool MixgroupSet::contains( int id ) const noexcept {
		if( id < 0 || id >= capacity )
			return false;

		return ( m_bits[ static_cast< std::size_t >( id ) / 32 ] & ( 1u << ( id % 32 ) ) ) != 0;
	}

	bool MixgroupSet::empty( ) const noexcept {
		return std::all_of( m_bits.begin( ), m_bits.end( ), []( std::uint32_t bits ) { return bits == 0; } );
	}

	bool channel_in_groups( const std::uint8_t* channel, const channel_layout_t& layout,
	                        const MixgroupSet& set ) noexcept {
		const std::uint8_t* groups = channel + layout.m_mixgroups;

		for( std::size_t index = 0; index < layout.m_mixgroup_count; ++index ) {
			const auto group = read< std::int32_t >( groups + index * sizeof( std::int32_t ) );
			if( set.contains( group ) )
				return true;
		}

		return false;
	}

	float heard_share( const std::uint8_t* channel, const channel_layout_t& layout, const heard_t& heard ) noexcept {
		if( !heard.m_silent.empty( ) && channel_in_groups( channel, layout, heard.m_silent ) )
			return 0.0f;

		if( heard.m_rest >= 1.0f )
			return 1.0f;

		const auto* sfx = read< const std::uint8_t* >( channel + layout.m_sfx );
		return ( sfx[ layout.m_sfx_flags ] & layout.m_ui_sound ) != 0 ? 1.0f : heard.m_rest;
	}

	std::size_t LoweredChannels::lower( const channel_list_t& list, const channel_layout_t& layout,
	                                    const heard_t& heard, std::ptrdiff_t offset, std::size_t count ) noexcept {
		m_count  = 0;
		m_offset = offset;
		m_values = std::min( count, max_values );

		if( !list.m_channels || !list.m_indices )
			return 0;

		std::size_t silenced = 0;
		for( int position = 0; position < list.m_index_count && m_count < max_channels; ++position ) {
			const int index = list.m_indices[ position ];
			if( index < 0 || static_cast< std::size_t >( index ) >= list.m_channel_count )
				continue;

			// a free channel has no sound.
			std::uint8_t* channel = list.m_channels + static_cast< std::size_t >( index ) * layout.m_size;
			const void*   sfx     = read< const void* >( channel + layout.m_sfx );
			if( !sfx )
				continue;

			const float share = heard_share( channel, layout, heard );
			if( share >= 1.0f )
				continue;

			// its floats are kept, then lowered.
			entry_t& entry  = m_entries[ m_count++ ];
			entry.m_channel = channel;
			entry.m_sfx     = sfx;
			std::memcpy( entry.m_values.data( ), channel + offset, m_values * sizeof( float ) );

			std::array< float, max_values > lowered;
			for( std::size_t value = 0; value < m_values; ++value )
				lowered[ value ] = entry.m_values[ value ] * share;

			std::memcpy( channel + offset, lowered.data( ), m_values * sizeof( float ) );

			if( share <= 0.0f )
				++silenced;
		}

		return silenced;
	}

	void LoweredChannels::restore( const channel_layout_t& layout ) noexcept {
		for( std::size_t index = 0; index < m_count; ++index ) {
			const entry_t& entry = m_entries[ index ];
			if( read< const void* >( entry.m_channel + layout.m_sfx ) == entry.m_sfx )
				std::memcpy( entry.m_channel + m_offset, entry.m_values.data( ), m_values * sizeof( float ) );
		}

		m_count = 0;
	}

	void RushFade::begin( ) noexcept {
		// how long nothing faded doesn't count.
		if( over( ) )
			m_sample = no_sample;

		m_rushes   = true;
		m_goes_out = true;
	}

	void RushFade::end( ) noexcept {
		m_rushes = false;
	}

	float RushFade::advance( std::int64_t sample ) noexcept {
		// a rush's first piece is quieter already.
		const std::int64_t passed = m_sample == no_sample ? piece_samples : sample - m_sample;
		m_sample                  = sample;

		// the mixer's clock may start over.
		const float seconds = static_cast< float >( std::clamp< std::int64_t >( passed, 0, samples_per_second ) ) /
		                      static_cast< float >( samples_per_second );

		if( !m_rushes && !m_goes_out ) {
			m_share = std::min( 1.0f, m_share + seconds / back_seconds );
			return m_share;
		}

		m_share = std::max( 0.0f, m_share - seconds / out_seconds );
		if( m_share <= 0.0f )
			m_goes_out = false;

		return m_share;
	}

	MixerMute*                          MixerMute::m_instance{ };
	std::atomic< MixerMute::mix_fn_t >  MixerMute::m_mix_original{ };
	std::atomic< MixerMute::duck_fn_t > MixerMute::m_duck_original{ };

	MixerMute::~MixerMute( ) {
		remove( );
	}

	bool MixerMute::install( const Module& engine, const game::engine_signatures_t& signatures ) {
		remove( );

		// is everything known on this OS, and does a channel's volumes fit what lower( ) keeps?
		const bool functions_known = signatures.sound_mix_channels && signatures.sound_duck_update &&
		                             signatures.sound_mixgroup_index;
		const bool volumes_fit = signatures.channel_volume_count &&
		                         signatures.channel_volume_count <= LoweredChannels::max_values;
		if( !functions_known || !volumes_fit || !signatures.channel_mixgroup_count )
			return false;

		sound_mixer_t mixer;
		if( !mixer.find( engine, signatures ) )
			return false;

		// the two functions, and the lookup by name that S_GetMixGroupIndex calls.
		const Address mix   = engine.find( signatures.sound_mix_channels );
		const Address duck  = engine.find( signatures.sound_duck_update );
		const Address index = engine.find( signatures.sound_mixgroup_index );
		if( !mix || !duck || !index )
			return false;

		const Address find = index.add( signatures.xref_sound_mixgroup_index_find ).call_target( );
		if( !engine.contains( find ) )
			return false;

		m_layout.m_size           = sizeof( sdk::channel_t );
		m_layout.m_sfx            = offsetof( sdk::channel_t, sfx );
		m_layout.m_volumes        = signatures.channel_volumes;
		m_layout.m_volume_count   = signatures.channel_volume_count;
		m_layout.m_mixgroups      = signatures.channel_mixgroups;
		m_layout.m_mixgroup_count = signatures.channel_mixgroup_count;
		m_layout.m_duck_volume    = signatures.channel_duck_volume;
		m_layout.m_sfx_flags      = signatures.sfx_flags;
		m_layout.m_ui_sound       = signatures.sfx_ui_sound;

		m_mixer         = mixer;
		m_find_group    = find.as< find_group_fn_t >( );
		m_mix_prologue  = signatures.sound_mix_channels_prologue;
		m_duck_prologue = signatures.sound_duck_update_prologue;
		m_duck_function = duck;
		m_mix_function  = mix;

		return true;
	}

	void MixerMute::remove( ) {
		if( !installed( ) )
			return;

		// nothing fades any more either: the game goes on without us.
		m_mixer.lock( );
		m_groups_muted = false;
		m_rushes       = false;
		m_rush_fades   = false;
		m_heard        = { };
		m_fade         = { };
		follow( );
		m_mixer.unlock( );

		m_mix_function  = { };
		m_duck_function = { };
	}

	void MixerMute::set_groups( const char* const* names, std::size_t count ) noexcept {
		m_names      = names;
		m_name_count = count;
	}

	void MixerMute::mute_groups( bool muted ) {
		if( !installed( ) || muted == m_groups_muted )
			return;

		m_mixer.lock( );
		m_groups_muted = muted;
		m_retry        = 0;
		resolve_groups( );
		follow( );
		m_mixer.unlock( );
	}

	void MixerMute::mute_rush( bool rushes ) {
		if( !installed( ) || rushes == m_rushes )
			return;

		m_mixer.lock( );
		m_rushes = rushes;

		if( rushes ) {
			m_rush_fades = true;
			m_back.store( false, std::memory_order_relaxed );
			m_fade.begin( );
		}
		else
			m_fade.end( );

		follow( );

		// the detours didn't go in: the rush is heard.
		m_rush_fades = m_rush_fades && m_mix.installed( );
		m_mixer.unlock( );
	}

	bool MixerMute::sound_came_back( ) {
		if( !m_rush_fades || !m_back.load( std::memory_order_relaxed ) )
			return false;

		m_mixer.lock( );
		m_rush_fades = false;
		follow( );
		m_mixer.unlock( );

		return true;
	}

	void MixerMute::resolve_groups( ) noexcept {
		m_heard.m_silent.clear( );

		for( std::size_t index = 0; m_groups_muted && index < m_name_count; ++index )
			m_heard.m_silent.add( m_find_group( m_names[ index ] ) );
	}

	void MixerMute::retry_groups( ) noexcept {
		if( m_groups_muted && m_heard.m_silent.empty( ) && ++m_retry % retry_interval == 0 )
			resolve_groups( );
	}

	void MixerMute::follow( ) {
		const bool muted = m_groups_muted || m_rush_fades;
		if( muted == m_mix.installed( ) )
			return;

		if( !muted )
			remove_detours( );
		else if( !m_instance || m_instance == this ) {
			// only one object can have the detours.
			m_instance = this;
			install_detours( );
		}
	}

	void MixerMute::remove_detours( ) {
		// a detour another tool hooked over stays, and so does the original it may still call through.
		if( m_mix.installed( ) && m_mix.remove( ) )
			m_mix_original.store( nullptr, std::memory_order_release );

		if( m_duck.installed( ) && m_duck.remove( ) )
			m_duck_original.store( nullptr, std::memory_order_release );

		if( !m_mix.installed( ) && !m_duck.installed( ) && m_instance == this )
			m_instance = nullptr;
	}

	void MixerMute::install_detours( ) {
		void* const mix_replacement  = reinterpret_cast< void* >( &MixChannels );
		void* const duck_replacement = reinterpret_cast< void* >( &DuckUpdate );

		if( m_mix.install( m_mix_function.as< void* >( ), m_mix_prologue, mix_replacement ) )
			m_mix_original.store( reinterpret_cast< mix_fn_t >( m_mix.trampoline( ) ), std::memory_order_release );

		if( m_duck.install( m_duck_function.as< void* >( ), m_duck_prologue, duck_replacement ) )
			m_duck_original.store( reinterpret_cast< duck_fn_t >( m_duck.trampoline( ) ), std::memory_order_release );

		// both or neither: a half mute would duck under silent voices.
		if( !m_mix.installed( ) || !m_duck.installed( ) )
			remove_detours( );
	}

	channel_list_t MixerMute::channels( ) const noexcept {
		channel_list_t all{ };
		all.m_channels      = reinterpret_cast< std::uint8_t* >( m_mixer.m_channels );
		all.m_channel_count = m_mixer.m_max_channels;

		return all;
	}

	std::size_t MixerMute::lower_painted( const void* list, std::int64_t end ) noexcept {
		retry_groups( );

		m_heard.m_rest = m_fade.advance( end );
		m_back.store( m_fade.over( ), std::memory_order_relaxed );

		// the list: how many, then their indices.
		const auto*    bytes   = static_cast< const std::uint8_t* >( list );
		channel_list_t painted = channels( );
		painted.m_indices      = reinterpret_cast< const std::int16_t* >( bytes + mix_list_indices );
		painted.m_index_count  = read< int >( bytes );

		return m_mix_volumes.lower( painted, m_layout, m_heard, m_layout.m_volumes, m_layout.m_volume_count );
	}

	void MixerMute::lower_summed( ) noexcept {
		// every playing channel.
		channel_list_t active = channels( );
		active.m_indices      = m_mixer.m_active_list;
		active.m_index_count  = *m_mixer.m_active_count;

		m_duck_volumes.lower( active, m_layout, m_heard, m_layout.m_duck_volume, 1 );
	}

	void P2SR_CDECL MixerMute::MixChannels( void* list, std::uint32_t end_low, std::int32_t end_high, int kind,
	                                        int rate, int divisor ) {
		const mix_fn_t original = m_mix_original.load( std::memory_order_acquire );
		if( !original )
			return;

		MixerMute* const   mute = list ? m_instance : nullptr;
		const std::int64_t end  = static_cast< std::int64_t >( end_high ) * ( std::int64_t{ 1 } << 32 ) + end_low;

		const std::size_t silenced = mute ? mute->lower_painted( list, end ) : 0;

		// the engine paints, and the channels get their volumes back.
		original( list, end_low, end_high, kind, rate, divisor );

		if( mute ) {
			mute->m_mix_volumes.restore( mute->m_layout );
			mute->m_silenced.fetch_add( silenced, std::memory_order_relaxed );
		}
	}

	void P2SR_CDECL MixerMute::DuckUpdate( ) {
		const duck_fn_t original = m_duck_original.load( std::memory_order_acquire );
		if( !original )
			return;

		MixerMute* const mute = m_instance;
		if( mute )
			mute->lower_summed( );

		// the engine updates its triggers, and the channels get that volume back.
		original( );

		if( mute )
			mute->m_duck_volumes.restore( mute->m_layout );
	}

}
