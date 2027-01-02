#include "match_lobby.h"

#include "session_call.h"
#include "text.h"
#include "workshop_map.h"

#include <cstdio>
#include <cstring>

// the coop lobby on a workshop map, with the commands the stock game sends for one, so a partner needs no client
// (docs/re/coop.md, "Coop workshop maps").
namespace p2sr {
	namespace {
		constexpr const char* progress_command{ "Portal2::ClientWorkshopDownloadProgress" };
	}

	// -- the texts --

	bool MatchLobby::offer_text( const workshop_ids_t& map, char* out, std::size_t size ) {
		return fits( std::snprintf( out, size, "run clients PublishedFileID %llu FileHandle %llu PreviewFileHandle %llu",
		                            static_cast< unsigned long long >( map.m_item ),
		                            static_cast< unsigned long long >( map.m_file ),
		                            static_cast< unsigned long long >( map.m_picture ) ),
		             size );
	}

	// the stock game waits for exactly 1.
	bool MatchLobby::progress_text( std::uint64_t player, std::int32_t percent, char* out, std::size_t size ) {
		return fits( std::snprintf( out, size, "run all clxuid %llu workshop_map_progress %d.%02d",
		                            static_cast< unsigned long long >( player ), static_cast< int >( percent / 100 ),
		                            static_cast< int >( percent % 100 ) ),
		             size );
	}

	// -- the map --

	const char* MatchLobby::joined_workshop_map( ) const {
		const bool joined = connected( ) && m_state.m_role == lobby_role_t::guest;

		return joined && workshop_map( m_state.m_map ) ? m_state.m_map : nullptr;
	}

	// -- the players --

	std::uint64_t MatchLobby::player_id( const sdk::key_symbols_t& symbols, const sdk::KeyValues* settings,
	                                     bool host ) noexcept {
		return sdk::key_uint64( symbols, settings, host ? "members/machine0/player0/xuid" : "members/machine1/player0/xuid" );
	}

	std::uint64_t MatchLobby::player_id( bool partner ) const {
		sdk::IMatchSession* const found = session( );
		const bool                host  = m_state.m_role == lobby_role_t::host;

		return found ? player_id( m_symbols, found->GetSessionSettings( ), host != partner ) : 0;
	}

	// -- what comes in --

	bool MatchLobby::on_workshop_event( const char* name, const sdk::KeyValues* event ) {
		// how much of the map a player has. every player's comes to all, this one's too.
		if( std::strcmp( name, "Command::Portal2::ClientWorkshopDownloadProgress" ) == 0 ) {
			if( sdk::key_uint64( m_symbols, event, "clxuid" ) == player_id( true ) )
				note_progress( static_cast< std::int32_t >(
				    sdk::key_float( m_symbols, event, "workshop_map_progress" ) * 100.0f ) );

			return true;
		}

		// the partner takes commands now.
		if( std::strcmp( name, "Command::CommunityCoopPartnerHistoryInfoComplete" ) == 0 ) {
			m_partner_listens = m_state.m_role == lobby_role_t::host;
			m_dirty           = true;

			return true;
		}

		if( std::strcmp( name, "Command::CommunityCoopStartDownloadingMap" ) != 0 )
			return false;

		// the host names the map to play. what it had of the last one doesn't count.
		if( m_state.m_role != lobby_role_t::guest )
			return true;

		m_offer.m_item    = sdk::key_uint64( m_symbols, event, "PublishedFileID" );
		m_offer.m_file    = sdk::key_uint64( m_symbols, event, "FileHandle" );
		m_offer.m_picture = sdk::key_uint64( m_symbols, event, "PreviewFileHandle" );
		m_partner_percent = -1;
		m_dirty           = true;
		++m_offers;

		return true;
	}

	// a partner that starts to download isn't ready any more.
	void MatchLobby::note_progress( std::int32_t percent ) noexcept {
		m_partner_percent = percent;
		m_dirty           = true;

		if( percent < 100 && m_state.m_role == lobby_role_t::host && workshop_session( m_state ) )
			m_partner_ready = false;
	}

	// -- what goes out --

	bool MatchLobby::send( const char* command, const char* text ) {
		sdk::IMatchSession* const current = usable( ) ? session( ) : nullptr;

		return current && call_with_tree( current->Command, m_symbols, command, text );
	}

	// both players start at nothing: a stock partner goes on once both say 1, and the last map's may still be there.
	bool MatchLobby::offer_map( const workshop_ids_t& map ) {
		if( m_state.m_role != lobby_role_t::host || !m_state.m_partner || !map.m_file )
			return false;

		char text[ 160 ];

		for( const bool partner : { false, true } ) {
			if( !progress_text( player_id( partner ), 0, text, sizeof( text ) ) || !send( progress_command, text ) )
				return false;
		}

		return send( "CommunityCoopStart", "run clients mode coop" ) && offer_text( map, text, sizeof( text ) ) &&
		       send( "CommunityCoopStartDownloadingMap", text );
	}

	bool MatchLobby::send_progress( std::int32_t percent ) {
		const std::uint64_t player = m_state.m_partner ? player_id( false ) : 0;
		char                text[ 128 ];

		return player && progress_text( player, percent, text, sizeof( text ) ) && send( progress_command, text );
	}

	bool MatchLobby::send_ready( ) {
		const std::uint64_t player = m_state.m_role == lobby_role_t::guest ? player_id( false ) : 0;
		char                text[ 96 ];
		std::snprintf( text, sizeof( text ), "run host clxuid %llu clflags default", static_cast< unsigned long long >( player ) );

		return player && send( "Portal2::ClientReadyToStart", text );
	}

	void MatchLobby::send_history_end( ) {
		send( "CommunityCoopPartnerHistoryInfoComplete", "run host" );
	}

}
