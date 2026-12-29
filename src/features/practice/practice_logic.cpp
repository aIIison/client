#include "practice_logic.h"

#include "text.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace p2sr::practice {

	bool Bookmarks::save( std::size_t slot, const char* map, const player_state_t& player ) noexcept {
		if( slot < 1 || slot > bookmark_slots )
			return false;

		if( !map || !map[ 0 ] )
			return false;

		bookmark_t& bookmark = m_slots[ slot - 1 ];
		bookmark.m_set       = true;
		copy_text( bookmark.m_map, sizeof( bookmark.m_map ), map );
		bookmark.m_position = player.m_position;
		bookmark.m_angles   = player.m_angles;
		bookmark.m_velocity = player.m_velocity;

		return true;
	}

	const bookmark_t* Bookmarks::find( std::size_t slot, const char* map ) const noexcept {
		if( slot < 1 || slot > bookmark_slots || !map )
			return nullptr;

		const bookmark_t& bookmark = m_slots[ slot - 1 ];
		return bookmark.m_set && std::strcmp( bookmark.m_map, map ) == 0 ? &bookmark : nullptr;
	}

	void Restore::remember( std::int32_t cheats, float timescale ) noexcept {
		if( m_saved )
			return;

		m_saved     = true;
		m_cheats    = cheats;
		m_timescale = timescale;
	}

	std::size_t Restore::take_commands( char ( &out )[ max_commands ][ command_length ] ) noexcept {
		std::size_t count = 0;

		// noclip first: it needs cheats.
		if( m_noclip )
			copy_text( out[ count++ ], command_length, "noclip 0" );

		if( m_saved ) {
			char value[ 24 ];
			format_fixed( value, sizeof( value ), m_timescale, 3 );
			std::snprintf( out[ count++ ], command_length, "host_timescale %s", value );
			std::snprintf( out[ count++ ], command_length, "sv_cheats %d", static_cast< int >( m_cheats ) );
		}

		// forget, so the next change remembers again.
		m_saved  = false;
		m_noclip = false;

		return count;
	}

	bool parse_slot( const char* text, std::size_t& slot ) noexcept {
		// one digit, from 1.
		if( !text || !text[ 0 ] || text[ 1 ] )
			return false;

		if( text[ 0 ] < '1' || text[ 0 ] > '9' )
			return false;

		slot = static_cast< std::size_t >( text[ 0 ] - '0' );
		return slot <= bookmark_slots;
	}

	bool parse_timescale( const char* text, float& value ) noexcept {
		double parsed = 0.0;
		if( !text || !parse_decimal( text, parsed ) )
			return false;

		if( parsed < 0.1 || parsed > 10.0 )
			return false;

		value = static_cast< float >( parsed );
		return true;
	}
}
