#include "stock_cm_timer.h"

#include "console.h"

namespace p2sr {

	StockCmTimer* StockCmTimer::m_instance{ };

	StockCmTimer::~StockCmTimer( ) {
		remove( );
	}

	bool StockCmTimer::install( const portal2_modules_t& modules ) {
		if( m_instance || installed( ) )
			return false;

		// the hook finds this object through m_instance, so that comes first.
		m_seen.store( seen_t::nothing, std::memory_order_relaxed );
		m_instance = this;

		// the panel's ShouldDraw is in one method table only: slot 11 of its CHudElement base's (docs/re/cm_hud.md).
		if( !m_ShouldDraw.install_in_table< &ShouldDraw >( &sdk::CHUDChallengeStats::ShouldDraw, modules.m_client ) )
			m_instance = nullptr;

		return installed( );
	}

	void StockCmTimer::remove( ) {
		m_ShouldDraw.remove( );

		if( m_instance == this )
			m_instance = nullptr;
	}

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

	bool StockCmTimer::ShouldDraw( sdk::CHUDChallengeStats* panel ) {
		// the game's own test always runs, as it follows the map and the chamber.
		StockCmTimer* const timer = m_instance;
		const bool          stock = m_ShouldDraw.original( panel );
		if( !stock || !timer )
			return stock;

		// it wants to draw: the row decides.
		const bool enabled = timer->m_enabled.load( std::memory_order_relaxed );
		timer->report( enabled ? seen_t::shown : seen_t::hidden );

		return draws( enabled, stock );
	}

}
