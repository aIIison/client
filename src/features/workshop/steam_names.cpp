#include "steam_names.h"

#include "local_maps.h"
#include "workshop_screen.h"

#include <algorithm>
#include <cstring>

namespace p2sr::workshop {
	void SteamNames::install( WorkshopScreen& page, LocalMaps& here, const steam_functions_t& functions ) {
		m_page  = &page;
		m_here  = &here;
		m_steam = functions;
	}

	void SteamNames::stop( ) {
		m_pending.clear( );
		m_asked.clear( );
		m_until_request = 0.0f;
		m_rest          = 0.0f;
	}

	std::string SteamNames::name( std::uint64_t player ) const {
		sdk::ISteamFriends* const friends = m_steam.m_friends( );
		const char* const         name    = friends ? m_steam.m_name( friends, player ) : nullptr;

		return name && std::strcmp( name, "[unknown]" ) != 0 ? name : "";
	}

	void SteamNames::await( std::uint64_t player, bool first ) {
		const auto same = [ player ]( const player_t& asked ) { return asked.m_id == player; };
		if( !player || std::any_of( m_asked.begin( ), m_asked.end( ), same ) )
			return;

		// a name already in line can move to the front.
		const auto waiting = std::find( m_pending.begin( ), m_pending.end( ), player );
		if( waiting != m_pending.end( ) ) {
			if( !first )
				return;

			m_pending.erase( waiting );
		}

		if( first )
			m_pending.insert( m_pending.begin( ), player );
		else
			m_pending.push_back( player );
	}

	void SteamNames::ask_batch( ) {
		// Steam may have gone away since the page came.
		sdk::ISteamFriends* const friends = m_steam.m_friends( );
		if( !friends )
			return;

		const std::size_t count = std::min( request_limit, m_pending.size( ) );
		for( std::size_t index = 0; index < count; ++index ) {
			const std::uint64_t player = m_pending[ index ];
			m_steam.m_ask_name( friends, player, true );
			m_asked.push_back( { player, 0 } );
		}

		m_pending.erase( m_pending.begin( ), m_pending.begin( ) + count );
	}

	void SteamNames::tick( float seconds ) {
		// a slow frame still gets just one batch.
		if( m_until_request > 0.0f )
			m_until_request -= seconds;

		if( !m_pending.empty( ) && m_until_request <= 0.0f ) {
			ask_batch( );
			m_until_request = request_seconds;
		}

		if( m_asked.empty( ) )
			return;

		m_rest -= seconds;
		if( m_rest > 0.0f )
			return;

		m_rest = look_seconds;

		// tell the page and the local maps, keeping only names still on their way.
		std::size_t kept{ };
		for( player_t player : m_asked ) {
			const std::string found = name( player.m_id );
			if( !found.empty( ) ) {
				m_page->set_author( player.m_id, found );
				m_here->learn_author( player.m_id, found );
			}
			else if( ++player.m_looks < most_looks )
				m_asked[ kept++ ] = player;
		}

		m_asked.resize( kept );
	}
}
