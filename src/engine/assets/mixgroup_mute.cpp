#include "mixgroup_mute.h"

#include "interfaces/sound.h"

#include <algorithm>
#include <cstring>

namespace p2sr {

	namespace {
		// the mixer's channel list (MIX_PaintChannels' own): an int count,
		// then int16 channel indices.
		constexpr std::ptrdiff_t mix_list_indices{ 4 };

		// how many paints pass between two lookups while no group was found.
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
		return id >= 0 && id < capacity &&
		       ( m_bits[ static_cast< std::size_t >( id ) / 32 ] & ( 1u << ( id % 32 ) ) ) != 0;
	}

	bool MixgroupSet::empty( ) const noexcept {
		return std::all_of( m_bits.begin( ), m_bits.end( ), []( std::uint32_t bits ) { return bits == 0; } );
	}

	bool channel_in_groups( const std::uint8_t* channel, const channel_layout_t& layout,
	                        const MixgroupSet& set ) noexcept {
		for( std::size_t index = 0; index < layout.m_mixgroup_count; ++index ) {
			if( set.contains( read< std::int32_t >(
			        channel + layout.m_mixgroups + static_cast< std::ptrdiff_t >( index * sizeof( std::int32_t ) ) ) ) )
				return true;
		}

		return false;
	}

	std::size_t SilencedChannels::silence( std::uint8_t* channels, std::size_t channel_count,
	                                       const std::int16_t* indices, int index_count, const channel_layout_t& layout,
	                                       const MixgroupSet& set, std::ptrdiff_t offset, std::size_t count ) noexcept {
		m_count  = 0;
		m_offset = offset;
		m_values = std::min( count, max_values );

		if( !channels || !indices || set.empty( ) )
			return 0;

		for( int position = 0; position < index_count && m_count < max_channels; ++position ) {
			const int index = indices[ position ];
			if( index < 0 || static_cast< std::size_t >( index ) >= channel_count )
				continue;

			std::uint8_t* channel = channels + static_cast< std::size_t >( index ) * layout.m_size;
			const void*   sfx     = read< const void* >( channel + layout.m_sfx );
			if( !sfx || !channel_in_groups( channel, layout, set ) )
				continue;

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

		const bool known =
		    signatures.sound_mix_channels && signatures.sound_duck_update && signatures.sound_mixgroup_index &&
		    signatures.sound_stop_all && signatures.sound_mutex_module && signatures.thread_mutex_lock_export &&
		    signatures.thread_mutex_unlock_export && signatures.sound_max_channels && signatures.channel_volume_count &&
		    signatures.channel_volume_count <= SilencedChannels::max_values && signatures.channel_mixgroup_count;
		if( !engine || !known )
			return false;

		const Module tier0{ signatures.sound_mutex_module };
		if( !tier0 )
			return false;

		const Address mix      = engine.find( signatures.sound_mix_channels );
		const Address duck     = engine.find( signatures.sound_duck_update );
		const Address index    = engine.find( signatures.sound_mixgroup_index );
		const Address stop_all = engine.find( signatures.sound_stop_all );
		auto*         lock     = tier0.export_function< mutex_fn_t >( signatures.thread_mutex_lock_export );

		auto* unlock = tier0.export_function< mutex_fn_t >( signatures.thread_mutex_unlock_export );
		if( !mix || !duck || !index || !stop_all || !lock || !unlock )
			return false;

		// the globals S_StopAllSounds names (as SoundReload finds them) and
		// the lookup S_GetMixGroupIndex calls, all in the engine's image.
		const Address find     = index.add( signatures.xref_sound_mixgroup_index_find ).call_target( );
		const Address mutex    = stop_all.operand( signatures.xref_sound_stop_all_mutex );
		const Address count    = stop_all.operand( signatures.xref_sound_stop_all_active_count );
		const Address list     = stop_all.operand( signatures.xref_sound_stop_all_active_list );
		const Address channels = stop_all.operand( signatures.xref_sound_stop_all_channels );

		const bool inside = engine.contains( find ) && engine.contains( mutex ) &&
		                    engine.contains( count, sizeof( int ) ) &&
		                    engine.contains( list, sizeof( std::int16_t ) * signatures.sound_max_channels ) &&
		                    engine.contains( channels, sizeof( sdk::channel_t ) * signatures.sound_max_channels );
		if( !inside )
			return false;

		m_layout.m_size           = sizeof( sdk::channel_t );
		m_layout.m_sfx            = offsetof( sdk::channel_t, sfx );
		m_layout.m_volumes        = signatures.channel_volumes;
		m_layout.m_volume_count   = signatures.channel_volume_count;
		m_layout.m_mixgroups      = signatures.channel_mixgroups;
		m_layout.m_mixgroup_count = signatures.channel_mixgroup_count;
		m_layout.m_duck_volume    = signatures.channel_duck_volume;
		m_mix_prologue            = signatures.sound_mix_channels_prologue;
		m_duck_prologue           = signatures.sound_duck_update_prologue;
		m_find_group              = find.as< find_group_fn_t >( );
		m_mutex                   = mutex.as< void* >( );
		m_lock                    = lock;
		m_unlock                  = unlock;
		m_channels                = channels.as< std::uint8_t* >( );
		m_channel_count           = signatures.sound_max_channels;
		m_active_count            = count.as< const int* >( );
		m_active_list             = list.as< const std::int16_t* >( );
		m_duck_function           = duck;
		m_mix_function            = mix;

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

	bool MixgroupMute::has_groups( ) noexcept {
		if( m_groups.empty( ) && ++m_retry % retry_interval == 0 )
			resolve_groups( );

		return !m_groups.empty( );
	}

	void MixgroupMute::remove_detours( ) {
		// a detour another tool hooked over stays, and so does the original
		// it may still call through.
		if( m_mix.installed( ) && m_mix.remove( ) )
			m_mix_original.store( nullptr, std::memory_order_release );

		if( m_duck.installed( ) && m_duck.remove( ) )
			m_duck_original.store( nullptr, std::memory_order_release );

		if( !m_mix.installed( ) && !m_duck.installed( ) && m_instance == this )
			m_instance = nullptr;
	}

	void MixgroupMute::set_enabled( bool enabled ) {
		if( !installed( ) || enabled == m_mix.installed( ) || ( enabled && m_instance && m_instance != this ) )
			return;

		m_lock( m_mutex );

		if( !enabled ) {
			remove_detours( );
		}
		else {
			m_retry    = 0;
			m_instance = this;
			resolve_groups( );

			if( m_mix.install( m_mix_function.as< void* >( ), m_mix_prologue,
			                   reinterpret_cast< void* >( &MixChannels ) ) )
				m_mix_original.store( reinterpret_cast< mix_fn_t >( m_mix.trampoline( ) ), std::memory_order_release );

			if( m_duck.install( m_duck_function.as< void* >( ), m_duck_prologue,
			                    reinterpret_cast< void* >( &DuckUpdate ) ) )
				m_duck_original.store( reinterpret_cast< duck_fn_t >( m_duck.trampoline( ) ),
				                       std::memory_order_release );

			// both or neither: a half mute would duck under silent voices.
			if( !m_mix.installed( ) || !m_duck.installed( ) )
				remove_detours( );
		}

		m_unlock( m_mutex );
	}

	void P2SR_CDECL MixgroupMute::MixChannels( void* list, std::uint32_t end_low, std::int32_t end_high, int kind,
	                                           int rate, int divisor ) {
		const mix_fn_t original = m_mix_original.load( std::memory_order_acquire );
		if( !original )
			return;

		MixgroupMute* mute     = m_instance;
		std::size_t   silenced = 0;

		if( mute && list && mute->has_groups( ) ) {
			const auto* bytes = static_cast< const std::uint8_t* >( list );
			silenced          = mute->m_silenced_mix.silence(
                mute->m_channels, mute->m_channel_count,
                reinterpret_cast< const std::int16_t* >( bytes + mix_list_indices ), read< int >( bytes ),
                mute->m_layout, mute->m_groups, mute->m_layout.m_volumes, mute->m_layout.m_volume_count );
		}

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

		if( mute && mute->has_groups( ) )
			silenced = mute->m_silenced_duck.silence( mute->m_channels, mute->m_channel_count, mute->m_active_list,
			                                          *mute->m_active_count, mute->m_layout, mute->m_groups,
			                                          mute->m_layout.m_duck_volume, 1 );

		original( );

		if( silenced )
			mute->m_silenced_duck.restore( mute->m_layout );
	}

}
