#include "hide_coop_score.h"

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
			hide->m_hidden.fetch_add( 1, std::memory_order_relaxed );
			return false;
		}

		return original( self );
	}

}
