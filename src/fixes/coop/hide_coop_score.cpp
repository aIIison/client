#include "hide_coop_score.h"

#include "console.h"
#include "fixes_signatures.h"

namespace p2sr {

	HideCoopScore* HideCoopScore::m_instance{ };

	HideCoopScore::~HideCoopScore( ) {
		remove( );
	}

	bool HideCoopScore::install( const portal2_modules_t& modules ) {
		if( m_instance || installed( ) )
			return false;

		const game::fixes_signatures_t* game = game::fixes( );
		if( !modules.m_client || !game || !game->coop_score_should_draw )
			return false;

		// the panel's ShouldDraw is in one vtable slot only, its CHudElement base's (docs/re/coop_hud.md).
		void** slot = modules.m_client.unique_slot( modules.m_client.find( game->coop_score_should_draw ) );
		if( !slot )
			return false;

		// the hook finds this object through m_instance, so that comes first.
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

		// with the row off, the game decides.
		if( !hide->m_enabled.load( std::memory_order_relaxed ) )
			return original( self );

		// one line for the whole session, which the game tests read.
		if( !hide->m_reported.load( std::memory_order_relaxed ) ) {
			hide->m_reported.store( true, std::memory_order_relaxed );
			console_detail( "[p2sr] hide_coop_score: the coop score panel asked to draw and was kept hidden\n" );
		}

		return false;
	}

}
