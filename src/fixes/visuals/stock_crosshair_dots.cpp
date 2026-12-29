#include "stock_crosshair_dots.h"

#include "console.h"

namespace p2sr {

	StockCrosshairDots* StockCrosshairDots::m_instance{ };

	StockCrosshairDots::~StockCrosshairDots( ) {
		remove( );
	}

	bool StockCrosshairDots::install( ) {
		if( m_instance || installed( ) )
			return false;

		// the hook finds this object through m_instance, so that comes first.
		m_instance = this;
		m_reported = false;

		if( !m_DrawDots.install< &DrawDots >( &sdk::CHUDQuickInfo::DrawDots ) )
			m_instance = nullptr;

		return installed( );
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
