#include "stock_cm_timer.h"

#include "console.h"
#include "fixes_signatures.h"

namespace p2sr {

	StockCmTimer* StockCmTimer::m_instance{ };

	StockCmTimer::~StockCmTimer( ) {
		remove( );
	}

	bool StockCmTimer::install( const portal2_modules_t& modules ) {
		const game::fixes_signatures_t* game = game::fixes( );
		if( m_instance || m_should_draw.installed( ) || !modules.m_client || !game || !game->cm_stats_should_draw )
			return false;

		// the panel's own ShouldDraw has exactly one vtable entry: slot 11
		// of its primary vtable, its CHudElement base's (docs/re/cm_hud.md).
		void** slot = modules.m_client.unique_slot( modules.m_client.find( game->cm_stats_should_draw ) );
		if( !slot )
			return false;

		m_seen.store( seen_t::nothing, std::memory_order_relaxed );
		m_instance = this;

		if( !m_should_draw.install( slot, reinterpret_cast< void* >( &ShouldDraw ) ) ) {
			m_instance = nullptr;
			return false;
		}

		return true;
	}

	void StockCmTimer::remove( ) {
		m_should_draw.remove( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	// one line each time what happens to a wanted panel changes: the first
	// challenge mode frame, and the first one after each switch. the game
	// tests read them.
	void StockCmTimer::report( seen_t seen ) {
		if( m_seen.load( std::memory_order_relaxed ) == seen )
			return;

		m_seen.store( seen, std::memory_order_relaxed );

		if( seen == seen_t::hidden )
			console_detail(
			    "[p2sr] stock_cm_timer: the challenge mode timer panel asked to draw and was kept hidden\n" );
		else
			console_detail( "[p2sr] stock_cm_timer: the challenge mode timer panel draws\n" );
	}

	bool P2SR_THISCALL_HOOK StockCmTimer::ShouldDraw( void* self P2SR_EDX ) {
		StockCmTimer* timer    = m_instance;
		const auto    original = timer ? timer->m_should_draw.previous< should_draw_fn_t >( ) : nullptr;
		if( !original )
			return false;

		// the game's own test keeps running: it follows the map and the
		// chamber the way it does without the client.
		const bool stock = original( self );
		if( !stock )
			return false;

		const bool enabled = timer->m_enabled.load( std::memory_order_relaxed );
		timer->report( enabled ? seen_t::shown : seen_t::hidden );

		return draws( enabled, stock );
	}

}
