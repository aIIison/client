#include "avatar_cache.h"

#include "ui_images.h"

#include <algorithm>
#include <cstdio>

namespace p2sr {

	AvatarCache::images_t AvatarCache::ui_images( ) noexcept {
		images_t images{ };
		images.m_add    = []( void*, const char* name, std::int32_t width, std::int32_t height,
                           const std::uint8_t* rgba ) { return add_ui_image( name, width, height, rgba ); };
		images.m_remove = []( void*, const char* name ) { remove_ui_image( name ); };

		return images;
	}

	AvatarCache::~AvatarCache( ) {
		release( );
	}

	void AvatarCache::request( const std::uint64_t* ids, std::size_t count ) {
		if( !ids )
			count = 0;

		// the users listed now first, in the list's order.
		const std::uint32_t             now = ++m_requests;
		std::array< entry_t, capacity > kept{ };

		std::size_t kept_count = 0;
		for( std::size_t row = 0; row < count && kept_count < capacity; ++row ) {
			const std::uint64_t id = ids[ row ];
			if( id == 0 )
				continue;

			// listed twice: one picture.
			bool listed = false;
			for( std::size_t at = 0; at < kept_count && !listed; ++at )
				listed = kept[ at ].m_id == id;

			if( listed )
				continue;

			entry_t* found = nullptr;
			for( std::size_t at = 0; at < m_count && !found; ++at ) {
				if( m_entries[ at ].m_id == id )
					found = &m_entries[ at ];
			}

			entry_t& entry = kept[ kept_count++ ];

			if( found ) {
				entry       = *found;
				found->m_id = 0;  // moved: not freed below
			}
			else {
				// a new user: Steam is asked on the next tick; without Steam
				// the placeholder stays.
				entry          = { };
				entry.m_id     = id;
				entry.m_status = m_load ? avatar_status_t::pending : avatar_status_t::none;
			}

			entry.m_listed = now;
		}

		// then the answered users no longer listed, the latest listed first,
		// while there is room; a user Steam is still to answer is dropped.
		std::array< std::uint16_t, capacity > rest{ };
		std::size_t                           rest_count = 0;

		for( std::size_t at = 0; at < m_count; ++at ) {
			entry_t& entry = m_entries[ at ];
			if( entry.m_id == 0 )
				continue;

			if( entry.m_status == avatar_status_t::pending )
				drop( entry );
			else
				rest[ rest_count++ ] = static_cast< std::uint16_t >( at );
		}

		std::sort( rest.begin( ), rest.begin( ) + static_cast< std::ptrdiff_t >( rest_count ),
		           [ this ]( std::uint16_t left, std::uint16_t right ) {
			           return m_entries[ left ].m_listed > m_entries[ right ].m_listed;
		           } );

		for( std::size_t at = 0; at < rest_count; ++at ) {
			entry_t& entry = m_entries[ rest[ at ] ];

			if( kept_count < capacity )
				kept[ kept_count++ ] = entry;
			else
				drop( entry );
		}

		m_entries = kept;
		m_count   = kept_count;
		m_waiting = pending( );
		m_due_now = m_waiting;
		m_quiet   = 0.0f;
		m_arrived = false;
	}

	bool AvatarCache::tick( float seconds ) {
		if( m_waiting == 0 && !m_arrived )
			return false;

		m_quiet += seconds;

		bool        arrived = false;
		std::size_t loads   = 0;
		std::size_t waiting = 0;
		std::size_t due     = 0;

		for( std::size_t at = 0; at < m_count; ++at ) {
			entry_t& entry = m_entries[ at ];
			if( entry.m_status != avatar_status_t::pending )
				continue;

			// a due picture past the tick's budget waits for the next tick.
			entry.m_due -= seconds;

			if( entry.m_due <= 0.0f && loads < loads_per_tick ) {
				++loads;
				arrived = load( entry ) || arrived;
			}

			waiting += entry.m_status == avatar_status_t::pending ? 1 : 0;
			due += entry.m_status == avatar_status_t::pending && entry.m_due <= 0.0f ? 1 : 0;
		}

		m_waiting = waiting;
		m_due_now = due;
		m_arrived = m_arrived || arrived;

		return arrived;
	}

	bool AvatarCache::take_arrivals( ) noexcept {
		if( !m_arrived || m_due_now > 0 || m_quiet < settle_seconds )
			return false;

		m_arrived = false;
		return true;
	}

	const char* AvatarCache::source( std::uint64_t id ) const noexcept {
		for( std::size_t at = 0; at < m_count; ++at ) {
			if( m_entries[ at ].m_id == id && id != 0 )
				return m_entries[ at ].m_source;
		}

		return "";
	}

	void AvatarCache::release( ) {
		for( std::size_t at = 0; at < m_count; ++at )
			drop( m_entries[ at ] );

		m_count   = 0;
		m_waiting = 0;
		m_due_now = 0;
		m_arrived = false;
	}

	std::size_t AvatarCache::pending( ) const noexcept {
		std::size_t count = 0;

		for( std::size_t at = 0; at < m_count; ++at )
			count += m_entries[ at ].m_status == avatar_status_t::pending ? 1 : 0;

		return count;
	}

	std::size_t AvatarCache::ready( ) const noexcept {
		std::size_t count = 0;

		for( std::size_t at = 0; at < m_count; ++at )
			count += m_entries[ at ].m_status == avatar_status_t::ready ? 1 : 0;

		return count;
	}

	// asks Steam for the entry's picture; true when it became ready.
	bool AvatarCache::load( entry_t& entry ) {
		++entry.m_tries;
		const avatar_status_t status = m_load ? m_load( m_load_context, entry.m_id, m_scratch ) : avatar_status_t::none;
		if( status == avatar_status_t::pending ) {
			entry.m_status = entry.m_tries >= max_tries ? avatar_status_t::none : avatar_status_t::pending;
			entry.m_due    = retry_delay( entry.m_tries );

			return false;
		}

		entry.m_status = avatar_status_t::none;

		if( status != avatar_status_t::ready || !m_images.m_add )
			return false;

		std::snprintf( entry.m_name, sizeof( entry.m_name ), "avatar-%u", static_cast< unsigned >( ++m_serial ) );

		if( !m_images.m_add( m_images.m_context, entry.m_name, m_scratch.m_width, m_scratch.m_height,
		                     m_scratch.m_rgba ) ||
		    !ui_image_source( entry.m_name, entry.m_source, sizeof( entry.m_source ) ) ) {
			entry.m_name[ 0 ] = entry.m_source[ 0 ] = '\0';
			return false;
		}

		entry.m_status = avatar_status_t::ready;
		return true;
	}

	void AvatarCache::drop( entry_t& entry ) {
		if( entry.m_status == avatar_status_t::ready && entry.m_name[ 0 ] && m_images.m_remove )
			m_images.m_remove( m_images.m_context, entry.m_name );

		entry = { };
	}

}
