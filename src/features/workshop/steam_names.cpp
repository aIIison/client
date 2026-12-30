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
		m_waiting.clear( );
		m_asked         = 0;
		m_available     = request_limit;
		m_until_request = 0.0f;
		m_rest          = 0.0f;
	}

	std::string SteamNames::name( std::uint64_t player ) const {
		sdk::ISteamFriends* const friends = m_steam.m_friends( );
		const char* const         name    = friends ? m_steam.m_name( friends, player ) : nullptr;

		return name && std::strcmp( name, "[unknown]" ) != 0 ? name : "";
	}

	void SteamNames::await( std::uint64_t player, bool list_only ) {
		if( !player )
			return;

		const auto same  = [ player ]( const player_t& waiting ) { return waiting.m_id == player; };
		const auto known = std::find_if( m_waiting.begin( ), m_waiting.end( ), same );
		if( known != m_waiting.end( ) ) {
			if( !list_only )
				known->m_list_only = false;

			return;
		}

		m_waiting.push_back( { player, 0, list_only } );
		ask_batch( );
	}

	void SteamNames::leave_list( ) {
		const auto list_only = []( const player_t& player ) { return player.m_list_only; };
		const auto end       = std::remove_if( m_waiting.begin( ) + m_asked, m_waiting.end( ), list_only );
		m_waiting.erase( end, m_waiting.end( ) );
	}

	void SteamNames::ask_batch( ) {
		while( m_available > 0 && m_asked < m_waiting.size( ) ) {
			m_steam.m_ask_name( m_steam.m_friends( ), m_waiting[ m_asked ].m_id, true );
			++m_asked;
			--m_available;
			m_until_request = request_seconds;
		}
	}

	void SteamNames::tick( float seconds ) {
		// A slow frame still gets just one batch.
		if( m_until_request > 0.0f ) {
			m_until_request -= seconds;
			if( m_until_request <= 0.0f ) {
				m_available = request_limit;
				ask_batch( );
			}
		}

		if( m_asked == 0 )
			return;

		m_rest -= seconds;
		if( m_rest > 0.0f )
			return;

		m_rest = look_seconds;

		// Only a request already sent to Steam can time out. Keep the unanswered ones ahead of the queue.
		std::size_t kept{ };
		for( std::size_t index = 0; index < m_asked; ++index ) {
			player_t          player = m_waiting[ index ];
			const std::string found  = name( player.m_id );

			if( !found.empty( ) ) {
				m_page->set_author( player.m_id, found );
				m_here->learn_author( player.m_id, found );
			}
			else if( ++player.m_looks < most_looks )
				m_waiting[ kept++ ] = player;
		}

		m_waiting.erase( m_waiting.begin( ) + kept, m_waiting.begin( ) + m_asked );
		m_asked = kept;
	}
}
