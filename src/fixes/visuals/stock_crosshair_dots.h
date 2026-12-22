#pragma once

#include "abi.h"
#include "detour.h"
#include "portal2_context.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// the stock crosshair's dots hidden while a custom crosshair (#774,
	// docs/re/crosshair.md) is drawn in their place. The quickinfo panel
	// draws its four dots and the centre one through a helper of its own;
	// the helper is detoured and returns at once while hidden. The portal
	// brackets, which the panel draws itself, go with CrosshairScale's
	// set_hide_brackets. Everything on the game thread.
	class StockCrosshairDots {
	public:
		StockCrosshairDots( ) = default;
		~StockCrosshairDots( );
		StockCrosshairDots( const StockCrosshairDots& )            = delete;
		StockCrosshairDots& operator=( const StockCrosshairDots& ) = delete;

		// false, changing nothing, when the signature isn't on this OS or
		// doesn't match.
		bool install( const portal2_modules_t& modules );
		void remove( );

		void set_hidden( bool hidden ) noexcept {
			m_hidden.store( hidden, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_dots.installed( );
		}

	private:
		using dots_fn_t = void( P2SR_THISCALL* )( void* self, std::uint32_t colour, float alpha );

		static void P2SR_THISCALL_HOOK Dots( void* self P2SR_EDX, std::uint32_t colour, float alpha );

		static StockCrosshairDots* m_instance;

		Detour           m_dots;
		dots_fn_t        m_original{ };
		std::atomic_bool m_hidden{ };
		bool             m_reported{ };  // the first hidden draw was logged
	};

}
