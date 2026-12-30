#include "stock_cm_timer.h"

#include "console.h"
#include "fixes.h"

namespace p2sr {

	StockCmTimer* StockCmTimer::m_instance{ };

	StockCmTimer::StockCmTimer( )
	    : Feature{ "stock_cm_timer",
	               "show the game's own challenge mode timer (its Portals and Time panel) in challenge mode chambers, "
	               "next to the client's" } {
		row( "HUD", "Game's own timer", "Also shows the game's Portals and Time panel in challenge mode." );
		off_by_default( );
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
	}

	StockCmTimer::~StockCmTimer( ) {
		remove( );
	}

	void StockCmTimer::install( ) {
		// the hook finds this object through m_instance, so that comes first.
		m_seen.store( seen_t::nothing, std::memory_order_relaxed );
		m_instance = this;

		// the panel's ShouldDraw is in one method table only: slot 11 of its CHudElement base's (docs/re/cm_hud.md).
		if( m_ShouldDraw.install_in_table< &ShouldDraw >( &sdk::CHUDChallengeStats::ShouldDraw,
		                                                  get< Fixes >( ).modules( ).m_client ) )
			return;

		fail( sdk::CHUDChallengeStats::ShouldDraw.signature( ).ported( )
		          ? "the challenge mode timer panel's draw test wasn't found on this build; the panel shows as the game "
		            "has it"
		          : "not ported to this OS yet; the game's challenge mode timer panel shows as the game has it" );
	}

	void StockCmTimer::remove( ) {
		m_ShouldDraw.remove( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	void StockCmTimer::log_seen( seen_t seen ) {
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
		const bool enabled = timer->on( );
		timer->log_seen( enabled ? seen_t::shown : seen_t::hidden );

		return draws( enabled, stock );
	}

}
