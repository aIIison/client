#include "hide_coop_score.h"

#include "console.h"

namespace p2sr {

	HideCoopScore* HideCoopScore::m_instance{ };

	HideCoopScore::~HideCoopScore( ) {
		remove( );
	}

	bool HideCoopScore::install( const portal2_modules_t& modules ) {
		if( m_instance || installed( ) )
			return false;

		// the hook finds this object through m_instance, so that comes first.
		m_reported.store( false, std::memory_order_relaxed );
		m_instance = this;

		// the panel's ShouldDraw is in one method table only, its CHudElement base's (docs/re/coop_hud.md).
		if( !m_ShouldDraw.install_in_table< &ShouldDraw >( &sdk::CHudMultiplayerBasicInfo::ShouldDraw,
		                                                   modules.m_client ) )
			m_instance = nullptr;

		return installed( );
	}

	void HideCoopScore::remove( ) {
		m_ShouldDraw.remove( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	bool HideCoopScore::ShouldDraw( sdk::CHudMultiplayerBasicInfo* panel ) {
		// with the row off, the game decides.
		HideCoopScore* const hide = m_instance;
		if( !hide || !hide->m_enabled.load( std::memory_order_relaxed ) )
			return m_ShouldDraw.original( panel );

		// one line for the whole session, which the game tests read.
		if( !hide->m_reported.load( std::memory_order_relaxed ) ) {
			hide->m_reported.store( true, std::memory_order_relaxed );
			console_detail( "[p2sr] hide_coop_score: the coop score panel asked to draw and was kept hidden\n" );
		}

		return false;
	}

}
