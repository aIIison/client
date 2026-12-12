#include "avatar_cache.h"

#include "ui_images.h"

#include <cstdio>

namespace p2sr {

	AvatarCache::images_t AvatarCache::ui_images( ) noexcept {
		images_t images{ };
		images.m_add = []( void*, const char* name, std::int32_t width, std::int32_t height, const std::uint8_t* rgba ) {
			return add_ui_image( name, width, height, rgba );
		};
		images.m_remove = []( void*, const char* name ) {
			remove_ui_image( name );
		};
		return images;
	}

	AvatarCache::~AvatarCache( ) {
		release( );
	}

	bool AvatarCache::request( const std::uint64_t* ids, std::size_t count ) {
		if( !ids )
			count = 0;

		// keep the pictures of users still listed, in the list's order.
		std::array< entry_t, capacity > kept{ };
		std::size_t                     kept_count = 0;
		bool                            arrived    = false;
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
				continue;
			}

			// a new user: Steam is asked now, once.
			entry      = { };
			entry.m_id = id;
			arrived    = load( entry ) || arrived;
		}

		for( std::size_t at = 0; at < m_count; ++at ) {
			if( m_entries[ at ].m_id != 0 )
				drop( m_entries[ at ] );
		}

		m_entries = kept;
		m_count   = kept_count;
		return arrived;
	}

	bool AvatarCache::tick( float seconds ) {
		if( pending( ) == 0 ) {
			m_wait = 0.0f;
			return false;
		}

		m_wait += seconds;
		if( m_wait < retry_seconds )
			return false;

		m_wait       = 0.0f;
		bool arrived = false;
		for( std::size_t at = 0; at < m_count; ++at ) {
			if( m_entries[ at ].m_status == avatar_status_t::pending )
				arrived = load( m_entries[ at ] ) || arrived;
		}

		return arrived;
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
		m_count = 0;
		m_wait  = 0.0f;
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
			return false;
		}

		entry.m_status = avatar_status_t::none;
		if( status != avatar_status_t::ready || !m_images.m_add )
			return false;

		std::snprintf( entry.m_name, sizeof( entry.m_name ), "avatar-%u", static_cast< unsigned >( ++m_serial ) );
		if( !m_images.m_add( m_images.m_context, entry.m_name, m_scratch.m_width, m_scratch.m_height, m_scratch.m_rgba ) || !ui_image_source( entry.m_name, entry.m_source, sizeof( entry.m_source ) ) ) {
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
