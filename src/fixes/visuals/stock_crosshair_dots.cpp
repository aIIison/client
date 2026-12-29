#include "stock_crosshair_dots.h"

#include "client.h"
#include "console.h"

namespace p2sr {

	StockCrosshairDots* StockCrosshairDots::m_instance{ };

	StockCrosshairDots::StockCrosshairDots( ) : SelfAdding{ "stock_crosshair_dots", stage_t::first_frame } {
	}

	StockCrosshairDots::~StockCrosshairDots( ) {
		remove( );
	}

	void StockCrosshairDots::install( ) {
		// the hook finds this object through m_instance, so that comes first.
		m_instance = this;
		m_reported = false;

		// custom_crosshair's row works without it.
		client( ).require( m_DrawDots.install< &DrawDots >( &sdk::CHUDQuickInfo::DrawDots ),
		                   "custom_crosshair: the stock crosshair's dots weren't found on this build; they show under a "
		                   "custom crosshair" );
	}

	void StockCrosshairDots::remove( ) {
		m_DrawDots.remove( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	void StockCrosshairDots::DrawDots( sdk::CHUDQuickInfo* panel, std::uint32_t colour, float alpha ) {
		// the stock crosshair is on.
		StockCrosshairDots* const dots = m_instance;
		if( !dots || !dots->m_hidden.load( std::memory_order_relaxed ) ) {
			m_DrawDots.original( panel, colour, alpha );
			return;
		}

		// hidden: one line for the whole session, which the game tests read.
		if( !dots->m_reported ) {
			dots->m_reported = true;
			console_detail( "[p2sr] custom_crosshair: the stock crosshair's dots are hidden\n" );
		}
	}

}
