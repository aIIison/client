#include "community_coop_hold.h"

#include "client.h"
#include "coop/coop_lobby_screen.h"
#include "match_lobby.h"
#include "report.h"

#include <utility>

namespace p2sr {
	CommunityCoopHold* CommunityCoopHold::m_instance{ };

	CommunityCoopHold::CommunityCoopHold( ) : SelfAdding{ "community_coop", stage_t::first_frame } {
	}

	CommunityCoopHold::~CommunityCoopHold( ) {
		remove( );
	}

	void CommunityCoopHold::install( ) {
		// the hook finds this object through m_instance, so that comes first.
		m_instance = this;

		if( !m_Update.install< &Update >( &sdk::C_CommunityCoopManager::Update ) )
			fail( "the game's own way through a coop workshop map wasn't found, so the coop lobby has none" );
	}

	void CommunityCoopHold::remove( ) {
		if( m_instance != this )
			return;

		m_Update.remove( );
		m_instance = nullptr;
	}

	// the game's own way there also puts the map into the player's Workshop history.
	void CommunityCoopHold::report( Report& report ) const {
		report.state( "workshop_coop", holding( ) ? "client" : "stock" );
	}

	bool CommunityCoopHold::holding( ) const {
		return m_Update.installed( ) && get< coop_lobby::CoopLobbyScreen >( ).on( );
	}

	bool CommunityCoopHold::stop( sdk::C_CommunityCoopManager& manager ) noexcept {
		return std::exchange( manager.m_nState, sdk::C_CommunityCoopManager::CCM_IDLE ) ==
		       sdk::C_CommunityCoopManager::CCM_SENDING_CLIENT_HISTORY;
	}

	void CommunityCoopHold::Update( sdk::C_CommunityCoopManager* manager, float frame_time ) {
		const CommunityCoopHold* const hold = m_instance;

		if( !hold || !hold->holding( ) ) {
			m_Update.original( manager, frame_time );
			return;
		}

		// the game would send the maps this player played now, which its host waits for before it names the map.
		if( stop( *manager ) )
			hold->get< MatchLobby >( ).send_history_end( );
	}
}
