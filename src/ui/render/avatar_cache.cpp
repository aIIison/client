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

	AvatarCache::entry_t* AvatarCache::find( std::uint64_t id ) noexcept {
		for( std::size_t at = 0; at < m_count; ++at ) {
			if( m_entries[ at ].m_id == id )
				return &m_entries[ at ];
		}

		return nullptr;
	}

	// -- the list changes --

	void AvatarCache::request( const std::uint64_t* ids, std::size_t count ) {
		++m_requests;

		// the users listed now first, then the others while there is room.
		entries_t         kept{ };
		const std::size_t listed = keep_listed( ids, ids ? count : 0, kept );
		const std::size_t total  = keep_unlisted( kept, listed );

		// the new ones are asked for on the next tick.
		m_entries = kept;
		m_count   = total;
		m_waiting = pending( );
		m_due_now = m_waiting;
		m_quiet   = 0.0f;
		m_arrived = false;
	}

	std::size_t AvatarCache::keep_listed( const std::uint64_t* ids, std::size_t count, entries_t& kept ) {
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

			entry_t& entry = kept[ kept_count++ ];

			if( entry_t* found = find( id ) ) {
				entry       = *found;
				found->m_id = 0;  // moved: keep_unlisted passes it over
			}
			else {
				// a new user: Steam is asked on the next tick; without Steam
				// the placeholder stays.
				entry.m_id     = id;
				entry.m_status = m_load ? avatar_status_t::pending : avatar_status_t::none;
			}

			entry.m_listed = m_requests;
		}

		return kept_count;
	}

	std::size_t AvatarCache::keep_unlisted( entries_t& kept, std::size_t kept_count ) {
		std::array< std::uint16_t, capacity > rest{ };
		std::size_t                           rest_count = 0;

		// a user Steam is still to answer is dropped.
		for( std::size_t at = 0; at < m_count; ++at ) {
			entry_t& entry = m_entries[ at ];
			if( entry.m_id == 0 )
				continue;

			if( entry.m_status == avatar_status_t::pending )
				drop( entry );
			else
				rest[ rest_count++ ] = static_cast< std::uint16_t >( at );
		}

		// the latest listed first.
		std::sort( rest.begin( ), rest.begin( ) + static_cast< std::ptrdiff_t >( rest_count ),
		           [ this ]( std::uint16_t left, std::uint16_t right ) {
			           return m_entries[ left ].m_listed > m_entries[ right ].m_listed;
		           } );

		for( std::size_t at = 0; at < rest_count; ++at ) {
			entry_t& entry = m_entries[ rest[ at ] ];

			// the ones past the room are freed.
			if( kept_count < capacity )
				kept[ kept_count++ ] = entry;
			else
				drop( entry );
		}

		return kept_count;
	}

	// -- the pictures arrive --

	bool AvatarCache::tick( float seconds ) {
		if( m_waiting == 0 && !m_arrived )
			return false;

		m_quiet += seconds;

		bool        arrived = false;
		std::size_t loads   = 0;

		// how many are left waiting, and of them due, after this tick.
		std::size_t waiting = 0;
		std::size_t due     = 0;

		for( std::size_t at = 0; at < m_count; ++at ) {
			entry_t& entry = m_entries[ at ];
			if( entry.m_status != avatar_status_t::pending )
				continue;

			entry.m_due -= seconds;

			// only a few pictures a tick.
			if( entry.m_due <= 0.0f && loads < loads_per_tick ) {
				++loads;

				if( load( entry ) )
					arrived = true;
			}

			if( entry.m_status != avatar_status_t::pending )
				continue;

			// a due picture past the tick's budget waits for the next tick.
			++waiting;

			if( entry.m_due <= 0.0f )
				++due;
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

	bool AvatarCache::load( entry_t& entry ) {
		++entry.m_tries;
		const avatar_status_t status = m_load ? m_load( m_load_context, entry.m_id, m_scratch ) : avatar_status_t::none;

		// Steam is still fetching it: ask again later, up to a point.
		if( status == avatar_status_t::pending ) {
			entry.m_status = entry.m_tries >= max_tries ? avatar_status_t::none : avatar_status_t::pending;
			entry.m_due    = retry_delay( entry.m_tries );

			return false;
		}

		const bool ready = status == avatar_status_t::ready && add_image( entry );
		entry.m_status   = ready ? avatar_status_t::ready : avatar_status_t::none;

		return ready;
	}

	bool AvatarCache::add_image( entry_t& entry ) {
		if( !m_images.m_add )
			return false;

		std::snprintf( entry.m_name, sizeof( entry.m_name ), "avatar-%u", static_cast< unsigned >( ++m_serial ) );

		const bool added = m_images.m_add( m_images.m_context, entry.m_name, m_scratch.m_width, m_scratch.m_height,
		                                   m_scratch.m_rgba );
		if( added && ui_image_source( entry.m_name, entry.m_source, sizeof( entry.m_source ) ) )
			return true;

		entry.m_name[ 0 ] = entry.m_source[ 0 ] = '\0';
		return false;
	}

	void AvatarCache::drop( entry_t& entry ) {
		if( entry.m_status == avatar_status_t::ready && entry.m_name[ 0 ] && m_images.m_remove )
			m_images.m_remove( m_images.m_context, entry.m_name );

		entry = { };
	}

}
