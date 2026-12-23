#include "mixgroup_mute.h"

#include "interfaces/sound.h"

#include <algorithm>
#include <cstring>

namespace p2sr {

	namespace {
		// the mixer's channel list (MIX_PaintChannels' own): an int count, then int16 channel indices.
		constexpr std::ptrdiff_t mix_list_indices{ 4 };

		// how many calls pass between two lookups while no group was found.
		constexpr std::uint32_t retry_interval{ 512 };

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

	std::size_t SilencedChannels::silence( const channel_list_t& list, const channel_layout_t& layout,
	                                       const MixgroupSet& set, std::ptrdiff_t offset, std::size_t count ) noexcept {
		m_count  = 0;
		m_offset = offset;
		m_values = std::min( count, max_values );

		if( !list.m_channels || !list.m_indices || set.empty( ) )
			return 0;

		for( int position = 0; position < list.m_index_count && m_count < max_channels; ++position ) {
			const int index = list.m_indices[ position ];
			if( index < 0 || static_cast< std::size_t >( index ) >= list.m_channel_count )
				continue;

			// a free channel has no sound.
			std::uint8_t* channel = list.m_channels + static_cast< std::size_t >( index ) * layout.m_size;
			const void*   sfx     = read< const void* >( channel + layout.m_sfx );
			if( !sfx || !channel_in_groups( channel, layout, set ) )
				continue;

			// its floats are kept, then zeroed.
			entry_t& entry  = m_entries[ m_count++ ];
			entry.m_channel = channel;
			entry.m_sfx     = sfx;
			std::memcpy( entry.m_values.data( ), channel + offset, m_values * sizeof( float ) );
			std::memset( channel + offset, 0, m_values * sizeof( float ) );
		}

		return m_count;
	}

	void SilencedChannels::restore( const channel_layout_t& layout ) noexcept {
		for( std::size_t index = 0; index < m_count; ++index ) {
			const entry_t& entry = m_entries[ index ];
			if( read< const void* >( entry.m_channel + layout.m_sfx ) == entry.m_sfx )
				std::memcpy( entry.m_channel + m_offset, entry.m_values.data( ), m_values * sizeof( float ) );
		}

		m_count = 0;
	}

	MixgroupMute*                          MixgroupMute::m_instance{ };
	std::atomic< MixgroupMute::mix_fn_t >  MixgroupMute::m_mix_original{ };
	std::atomic< MixgroupMute::duck_fn_t > MixgroupMute::m_duck_original{ };

	MixgroupMute::~MixgroupMute( ) {
		remove( );
	}

	bool MixgroupMute::install( const Module& engine, const game::engine_signatures_t& signatures ) {
		remove( );

		// is everything known on this OS, and does a channel's volumes fit what silence( ) keeps?
		const bool functions_known = signatures.sound_mix_channels && signatures.sound_duck_update &&
		                             signatures.sound_mixgroup_index;
		const bool volumes_fit = signatures.channel_volume_count &&
		                         signatures.channel_volume_count <= SilencedChannels::max_values;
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

		m_mixer         = mixer;
		m_find_group    = find.as< find_group_fn_t >( );
		m_mix_prologue  = signatures.sound_mix_channels_prologue;
		m_duck_prologue = signatures.sound_duck_update_prologue;
		m_duck_function = duck;
		m_mix_function  = mix;

		return true;
	}

	void MixgroupMute::remove( ) {
		set_enabled( false );
		m_mix_function  = { };
		m_duck_function = { };
	}

	void MixgroupMute::set_groups( const char* const* names, std::size_t count ) noexcept {
		m_names      = names;
		m_name_count = count;
	}

	void MixgroupMute::resolve_groups( ) noexcept {
		m_groups.clear( );

		for( std::size_t index = 0; index < m_name_count; ++index )
			m_groups.add( m_find_group( m_names[ index ] ) );
	}

	bool MixgroupMute::any_groups( ) noexcept {
		if( m_groups.empty( ) && ++m_retry % retry_interval == 0 )
			resolve_groups( );

		return !m_groups.empty( );
	}

	void MixgroupMute::remove_detours( ) {
		// a detour another tool hooked over stays, and so does the original it may still call through.
		if( m_mix.installed( ) && m_mix.remove( ) )
			m_mix_original.store( nullptr, std::memory_order_release );

		if( m_duck.installed( ) && m_duck.remove( ) )
			m_duck_original.store( nullptr, std::memory_order_release );

		if( !m_mix.installed( ) && !m_duck.installed( ) && m_instance == this )
			m_instance = nullptr;
	}

	void MixgroupMute::install_detours( ) {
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

	void MixgroupMute::set_enabled( bool enabled ) {
		if( !installed( ) || enabled == m_mix.installed( ) )
			return;

		// only one object can have the detours.
		if( enabled && m_instance && m_instance != this )
			return;

		m_mixer.lock( );

		if( enabled ) {
			m_retry    = 0;
			m_instance = this;
			resolve_groups( );
			install_detours( );
		}
		else
			remove_detours( );

		m_mixer.unlock( );
	}

	channel_list_t MixgroupMute::channels( ) const noexcept {
		channel_list_t all{ };
		all.m_channels      = reinterpret_cast< std::uint8_t* >( m_mixer.m_channels );
		all.m_channel_count = m_mixer.m_max_channels;

		return all;
	}

	void P2SR_CDECL MixgroupMute::MixChannels( void* list, std::uint32_t end_low, std::int32_t end_high, int kind,
	                                           int rate, int divisor ) {
		const mix_fn_t original = m_mix_original.load( std::memory_order_acquire );
		if( !original )
			return;

		MixgroupMute* mute     = m_instance;
		std::size_t   silenced = 0;

		if( mute && list && mute->any_groups( ) ) {
			// the list: how many, then their indices.
			const auto*    bytes  = static_cast< const std::uint8_t* >( list );
			channel_list_t listed = mute->channels( );
			listed.m_indices      = reinterpret_cast< const std::int16_t* >( bytes + mix_list_indices );
			listed.m_index_count  = read< int >( bytes );

			const channel_layout_t& layout = mute->m_layout;
			silenced = mute->m_silenced_mix.silence( listed, layout, mute->m_groups, layout.m_volumes,
			                                         layout.m_volume_count );
		}

		// the engine paints, and the channels get their volumes back.
		original( list, end_low, end_high, kind, rate, divisor );

		if( silenced ) {
			mute->m_silenced_mix.restore( mute->m_layout );
			mute->m_silenced.fetch_add( silenced, std::memory_order_relaxed );
		}
	}

	void P2SR_CDECL MixgroupMute::DuckUpdate( ) {
		const duck_fn_t original = m_duck_original.load( std::memory_order_acquire );
		if( !original )
			return;

		MixgroupMute* mute     = m_instance;
		std::size_t   silenced = 0;

		if( mute && mute->any_groups( ) ) {
			// every playing channel, and the one volume the update sums.
			channel_list_t active = mute->channels( );
			active.m_indices      = mute->m_mixer.m_active_list;
			active.m_index_count  = *mute->m_mixer.m_active_count;

			const channel_layout_t& layout = mute->m_layout;
			silenced = mute->m_silenced_duck.silence( active, layout, mute->m_groups, layout.m_duck_volume, 1 );
		}

		// the engine updates its triggers, and the channels get that volume back.
		original( );

		if( silenced )
			mute->m_silenced_duck.restore( mute->m_layout );
	}

}
