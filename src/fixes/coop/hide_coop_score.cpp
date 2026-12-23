#include "hide_coop_score.h"

#include "console.h"
#include "fixes_signatures.h"

namespace p2sr {

	HideCoopScore* HideCoopScore::m_instance{ };

	HideCoopScore::~HideCoopScore( ) {
		remove( );
	}

	bool HideCoopScore::install( const portal2_modules_t& modules ) {
		const game::fixes_signatures_t* game = game::fixes( );
		if( m_instance || m_should_draw.installed( ) || !modules.m_client || !game || !game->coop_score_should_draw )
			return false;

		// the panel's own ShouldDraw has exactly one vtable entry: its
		// CHudElement base's (docs/re/coop_hud.md).
		void** slot = modules.m_client.unique_slot( modules.m_client.find( game->coop_score_should_draw ) );
		if( !slot )
			return false;

		m_reported.store( false, std::memory_order_relaxed );
		m_instance = this;

		if( !m_should_draw.install( slot, reinterpret_cast< void* >( &ShouldDraw ) ) ) {
			m_instance = nullptr;
			return false;
		}

		return true;
	}

	void HideCoopScore::remove( ) {
		m_should_draw.remove( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	bool P2SR_THISCALL_HOOK HideCoopScore::ShouldDraw( void* self P2SR_EDX ) {
		HideCoopScore* hide     = m_instance;
		const auto     original = hide ? hide->m_should_draw.previous< should_draw_fn_t >( ) : nullptr;
		if( !original )
			return false;

		if( hide->m_enabled.load( std::memory_order_relaxed ) ) {
			// one line for the game's whole session, the first time the
			// panel asks; the game tests read it.
			if( !hide->m_reported.load( std::memory_order_relaxed ) ) {
				hide->m_reported.store( true, std::memory_order_relaxed );
				console_detail( "[p2sr] hide_coop_score: the coop score panel asked to draw and was kept hidden\n" );
			}

			return false;
		}

		return original( self );
	}

}
