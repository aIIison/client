#include "hide_coop_score.h"

#include "console.h"
#include "fixes.h"

namespace p2sr {

	HideCoopScore* HideCoopScore::m_instance{ };

	HideCoopScore::HideCoopScore( )
	    : Feature{ "hide_coop_score",
	               "never draw the game's coop score panel (portals and steps) in coop maps and coop demos" } {
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
	}

	HideCoopScore::~HideCoopScore( ) {
		remove( );
	}

	void HideCoopScore::install( ) {
		// the hook finds this object through m_instance, so that comes first.
		m_reported.store( false, std::memory_order_relaxed );
		m_instance = this;

		// the panel's ShouldDraw is in one method table only, its CHudElement base's (docs/re/coop_hud.md).
		if( !m_ShouldDraw.install_in_table< &ShouldDraw >( &sdk::CHudMultiplayerBasicInfo::ShouldDraw,
		                                                   get< Fixes >( ).modules( ).m_client ) )
			fail( "the coop score panel's draw test wasn't found on this build; the panel shows in coop" );
	}

	void HideCoopScore::remove( ) {
		m_ShouldDraw.remove( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	bool HideCoopScore::ShouldDraw( sdk::CHudMultiplayerBasicInfo* panel ) {
		// with the row off, the game decides.
		HideCoopScore* const hide = m_instance;
		if( !hide || !hide->on( ) )
			return m_ShouldDraw.original( panel );

		// one line for the whole session, which the game tests read.
		if( !hide->m_reported.load( std::memory_order_relaxed ) ) {
			hide->m_reported.store( true, std::memory_order_relaxed );
			console_detail( "[p2sr] hide_coop_score: the coop score panel asked to draw and was kept hidden\n" );
		}

		return false;
	}

}
