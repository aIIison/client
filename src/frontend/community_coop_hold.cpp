#include "community_coop_hold.h"

#include <utility>

namespace p2sr {
	CommunityCoopHold* CommunityCoopHold::m_instance{ };

	CommunityCoopHold::~CommunityCoopHold( ) {
		remove( );
	}

	bool CommunityCoopHold::install( history_fn_t history, void* context ) {
		if( m_instance )
			return false;

		// the hook finds this object through m_instance, so that comes first.
		m_history  = history;
		m_context  = context;
		m_instance = this;

		if( m_Update.install< &Update >( &sdk::C_CommunityCoopManager::Update ) )
			return true;

		m_instance = nullptr;
		return false;
	}

	void CommunityCoopHold::remove( ) {
		if( m_instance != this )
			return;

		m_Update.remove( );
		m_instance = nullptr;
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

		if( stop( *manager ) && hold->m_history )
			hold->m_history( hold->m_context );
	}

}
