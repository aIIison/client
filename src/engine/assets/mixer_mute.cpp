#include "mixer_mute.h"

#include <algorithm>

namespace p2sr {

	namespace {
		// how many calls pass between two lookups while no group was found.
		constexpr std::uint32_t retry_interval{ 512 };

		// the mixer's clock, whatever the rate of a sound.
		constexpr std::int64_t samples_per_second{ 44100 };

		// a rush's sound, from all of it to none and back. the mixer paints it in pieces of about a thousand samples.
		constexpr float        out_seconds{ 0.04f };
		constexpr float        back_seconds{ 0.3f };
		constexpr std::int64_t piece_samples{ 1024 };

		// a sound this long is music or ambience, which goes on after a rush.
		constexpr float long_seconds{ 10.0f };

		constexpr std::size_t max_sound_name{ 512 };

		// where a channel keeps the volumes to lower, and how many they are.
		struct volume_range_t {
			float*      m_first;
			std::size_t m_count;
		};

		volume_range_t volumes_of( sdk::channel_t& channel, volumes_t volumes ) noexcept {
			if( volumes == volumes_t::summed )
				return { &channel.m_final_volume, 1 };

			return { channel.m_volumes, sdk::channel_t::volume_count };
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

	bool channel_in_groups( const sdk::channel_t& channel, const MixgroupSet& set ) noexcept {
		for( const int group : channel.m_mixgroups ) {
			if( set.contains( group ) )
				return true;
		}

		return false;
	}

	float heard_share( const sdk::channel_t& channel, const heard_t& heard ) noexcept {
		if( !heard.m_silent.empty( ) && channel_in_groups( channel, heard.m_silent ) )
			return 0.0f;

		if( heard.m_rest >= 1.0f )
			return 1.0f;

		return channel.sfx->ui_sound( ) ? 1.0f : heard.m_rest;
	}

	std::size_t LoweredChannels::lower( const channel_list_t& list, const heard_t& heard, volumes_t volumes ) noexcept {
		m_count   = 0;
		m_lowered = volumes;

		if( !list.m_channels || !list.m_indices )
			return 0;

		std::size_t silenced = 0;
		for( int position = 0; position < list.m_index_count && m_count < m_entries.size( ); ++position ) {
			const int index = list.m_indices[ position ];
			if( index < 0 || static_cast< std::size_t >( index ) >= list.m_channel_count )
				continue;

			// a free channel has no sound.
			sdk::channel_t& channel = list.m_channels[ index ];
			if( !channel.sfx )
				continue;

			const float share = heard_share( channel, heard );
			if( share >= 1.0f )
				continue;

			// its volumes are kept, then lowered.
			entry_t& entry  = m_entries[ m_count++ ];
			entry.m_channel = &channel;
			entry.m_sfx     = channel.sfx;

			const volume_range_t range = volumes_of( channel, volumes );
			for( std::size_t which = 0; which < range.m_count; ++which ) {
				entry.m_volumes[ which ] = range.m_first[ which ];
				range.m_first[ which ] *= share;
			}

			if( share <= 0.0f )
				++silenced;
		}

		return silenced;
	}

	void LoweredChannels::restore( ) noexcept {
		for( std::size_t index = 0; index < m_count; ++index ) {
			const entry_t& entry = m_entries[ index ];
			if( entry.m_channel->sfx != entry.m_sfx )
				continue;

			const volume_range_t range = volumes_of( *entry.m_channel, m_lowered );
			std::copy_n( entry.m_volumes.begin( ), range.m_count, range.m_first );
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

	MixerMute* MixerMute::m_instance{ };

	MixerMute::~MixerMute( ) {
		remove( );
	}

	bool MixerMute::install( sdk::IEngineSound* sound ) {
		remove( );
		m_sound = sound;

		// the two functions, and the lookup of a group by name.
		const auto paint = &sdk::PaintChannelList;
		const auto duck  = &sdk::UpdateDucking;
		const auto group = &sdk::FindMixGroup;
		if( !paint || !duck || !group || !m_mixer.find( ) )
			return false;

		m_duck_function  = duck;
		m_paint_function = paint;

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

		m_paint_function = { };
		m_duck_function  = { };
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

		if( m_sound )
			( rushes ? m_last_heard : m_last_rushed ) = m_sound->GetGuidForLastSoundEmitted( );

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

		// the hooks didn't go in: the rush is heard.
		m_rush_fades = m_rush_fades && m_PaintChannelList.installed( );
		m_mixer.unlock( );
	}

	void MixerMute::stop_rushed( ) const {
		struct sound_t {
			int             m_guid;
			sdk::CSfxTable* m_sfx;
		};

		std::array< sound_t, sdk::max_channels > rushed;
		std::size_t                              count = 0;

		// stopping one changes the list, so they are gathered first.
		m_mixer.lock( );
		for( int position = 0; position < *m_mixer.m_active_count && count < rushed.size( ); ++position ) {
			const sdk::channel_t& channel = m_mixer.m_channels[ m_mixer.m_active_list[ position ] ];
			if( channel.sfx && channel.guid > m_last_heard && channel.guid <= m_last_rushed )
				rushed[ count++ ] = { channel.guid, channel.sfx };
		}
		m_mixer.unlock( );

		for( std::size_t index = 0; index < count; ++index ) {
			if( !goes_on( *rushed[ index ].m_sfx ) )
				m_sound->StopSoundByGuid( rushed[ index ].m_guid, true );
		}
	}

	bool MixerMute::goes_on( sdk::CSfxTable& sfx ) const {
		char              buffer[ max_sound_name ];
		const char* const name = sfx.getname( buffer, static_cast< int >( sizeof( buffer ) ) );

		if( sfx.ui_sound( ) || !name || m_sound->IsLoopingSound( name ) )
			return true;

		// a voice line's length isn't known, and it goes on too.
		const float seconds = m_sound->GetSoundDuration( name );
		return seconds == 0.0f || seconds > long_seconds;
	}

	bool MixerMute::sound_came_back( ) {
		// until it is back, as the last ones may only start now.
		if( m_sound && m_rush_fades && !m_rushes )
			stop_rushed( );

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
			m_heard.m_silent.add( sdk::FindMixGroup( m_names[ index ] ) );
	}

	void MixerMute::retry_groups( ) noexcept {
		if( m_groups_muted && m_heard.m_silent.empty( ) && ++m_retry % retry_interval == 0 )
			resolve_groups( );
	}

	void MixerMute::follow( ) {
		const bool muted = m_groups_muted || m_rush_fades;
		if( muted == m_PaintChannelList.installed( ) )
			return;

		if( !muted )
			remove_hooks( );
		else if( !m_instance || m_instance == this ) {
			// only one object can have the hooks.
			m_instance = this;
			install_hooks( );
		}
	}

	void MixerMute::remove_hooks( ) {
		// one that another tool hooked over stays, and then ours is still called.
		const bool paints_ended = m_PaintChannelList.remove( );
		const bool ducks_ended  = m_UpdateDucking.remove( );

		if( paints_ended && ducks_ended && m_instance == this )
			m_instance = nullptr;
	}

	void MixerMute::install_hooks( ) {
		m_PaintChannelList.install< &PaintChannelList >( m_paint_function );
		m_UpdateDucking.install< &UpdateDucking >( m_duck_function );

		// both or neither: a half mute would duck under silent voices.
		if( !m_PaintChannelList.installed( ) || !m_UpdateDucking.installed( ) )
			remove_hooks( );
	}

	channel_list_t MixerMute::channels( ) const noexcept {
		channel_list_t all{ };
		all.m_channels      = m_mixer.m_channels;
		all.m_channel_count = sdk::max_channels;

		return all;
	}

	std::size_t MixerMute::lower_painted( const sdk::channel_indices_t& list, std::int64_t end ) noexcept {
		retry_groups( );

		m_heard.m_rest = m_fade.advance( end );
		m_back.store( m_fade.over( ), std::memory_order_relaxed );

		channel_list_t painted = channels( );
		painted.m_indices      = list.m_indices;
		painted.m_index_count  = list.m_count;

		return m_mix_volumes.lower( painted, m_heard, volumes_t::painted );
	}

	void MixerMute::lower_summed( ) noexcept {
		// every playing channel.
		channel_list_t active = channels( );
		active.m_indices      = m_mixer.m_active_list;
		active.m_index_count  = *m_mixer.m_active_count;

		m_duck_volumes.lower( active, m_heard, volumes_t::summed );
	}

	void MixerMute::PaintChannelList( const sdk::channel_indices_t* list, std::int64_t end, int kind, int rate,
	                                  int divisor ) {
		MixerMute* const  mute     = list ? m_instance : nullptr;
		const std::size_t silenced = mute ? mute->lower_painted( *list, end ) : 0;

		// the engine paints, and the channels get their volumes back.
		m_PaintChannelList.original( list, end, kind, rate, divisor );

		if( mute ) {
			mute->m_mix_volumes.restore( );
			mute->m_silenced.fetch_add( silenced, std::memory_order_relaxed );
		}
	}

	void MixerMute::UpdateDucking( ) {
		MixerMute* const mute = m_instance;
		if( mute )
			mute->lower_summed( );

		// the engine updates its triggers, and the channels get that volume back.
		m_UpdateDucking.original( );

		if( mute )
			mute->m_duck_volumes.restore( );
	}

}
