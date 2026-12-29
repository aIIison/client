#include "steam_names.h"

#include "local_maps.h"
#include "workshop_screen.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace p2sr::workshop {
	void SteamNames::install( WorkshopScreen& page, LocalMaps& here, const steam_functions_t& functions ) {
		m_page  = &page;
		m_here  = &here;
		m_steam = functions;
	}

	void SteamNames::stop( ) {
		m_waiting.clear( );
	}

	std::string SteamNames::name( std::uint64_t player ) const {
		sdk::ISteamFriends* const friends = m_steam.m_friends( );
		const char* const         name    = friends ? m_steam.m_name( friends, player ) : nullptr;

		return name && std::strcmp( name, "[unknown]" ) != 0 ? name : "";
	}

	void SteamNames::await( std::uint64_t player ) {
		const auto same = [ player ]( const player_t& waiting ) { return waiting.m_id == player; };

		if( player == 0 || std::any_of( m_waiting.begin( ), m_waiting.end( ), same ) )
			return;

		m_steam.m_ask_name( m_steam.m_friends( ), player, true );
		m_waiting.push_back( { player, 0 } );
	}

	void SteamNames::tick( float seconds ) {
		if( m_waiting.empty( ) )
			return;

		m_rest -= seconds;
		if( m_rest > 0.0f )
			return;

		m_rest = look_seconds;

		// the ones that came are told and taken off, and so are those that never came.
		std::vector< player_t > waiting;

		for( player_t player : std::exchange( m_waiting, { } ) ) {
			const std::string found = name( player.m_id );

			if( !found.empty( ) ) {
				m_page->set_author( player.m_id, found );
				m_here->learn_author( player.m_id, found );
			}
			else if( ++player.m_looks < most_looks )
				waiting.push_back( player );
		}

		m_waiting = std::move( waiting );
	}
}
