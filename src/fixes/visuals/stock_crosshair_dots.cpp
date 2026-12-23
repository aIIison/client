#include "stock_crosshair_dots.h"

#include "console.h"
#include "fixes_signatures.h"

namespace p2sr {

	StockCrosshairDots* StockCrosshairDots::m_instance{ };

	StockCrosshairDots::~StockCrosshairDots( ) {
		remove( );
	}

	bool StockCrosshairDots::install( const portal2_modules_t& modules ) {
		if( m_instance || installed( ) )
			return false;

		const game::fixes_signatures_t* game = game::fixes( );
		if( !modules.m_client || !game || !game->crosshair_dots )
			return false;

		// the panel's helper that draws them.
		const Address dots = modules.m_client.find( game->crosshair_dots );
		if( !dots )
			return false;

		// the detour finds this object through m_instance, so that comes first.
		m_instance = this;
		m_reported = false;

		if( !m_dots.install( dots.as< void* >( ), game->crosshair_dots_prologue,
		                     reinterpret_cast< void* >( &Dots ) ) ) {
			m_instance = nullptr;
			return false;
		}

		// the way to the game's own.
		m_original = reinterpret_cast< dots_fn_t >( m_dots.trampoline( ) );
		return true;
	}

	void StockCrosshairDots::remove( ) {
		m_dots.remove( );
		m_original = nullptr;

		if( m_instance == this )
			m_instance = nullptr;
	}

	void P2SR_THISCALL_HOOK StockCrosshairDots::Dots( void* self P2SR_EDX, std::uint32_t colour, float alpha ) {
		StockCrosshairDots* dots = m_instance;
		if( !dots || !dots->m_original )
			return;

		// the stock crosshair is on.
		if( !dots->m_hidden.load( std::memory_order_relaxed ) ) {
			dots->m_original( self, colour, alpha );
			return;
		}

		// hidden: one line for the whole session, which the game tests read.
		if( !dots->m_reported ) {
			dots->m_reported = true;
			console_detail( "[p2sr] custom_crosshair: the stock crosshair's dots are hidden\n" );
		}
	}

}
