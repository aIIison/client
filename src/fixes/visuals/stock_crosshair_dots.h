#pragma once

#include "client/hud.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// hides the stock crosshair's dots while a custom one is drawn in their place (docs/re/crosshair.md). the
	// quickinfo panel draws its four dots and the centre one through a helper of its own, which is detoured and
	// returns at once while hidden. the portal brackets are CrosshairScale's (set_hide_brackets). game thread only.
	class StockCrosshairDots {
	public:
		StockCrosshairDots( ) = default;
		~StockCrosshairDots( );
		StockCrosshairDots( const StockCrosshairDots& )            = delete;
		StockCrosshairDots& operator=( const StockCrosshairDots& ) = delete;

		// false, changing nothing, when the signature isn't on this OS or doesn't match.
		bool install( );
		void remove( );

		void set_hidden( bool hidden ) noexcept {
			m_hidden.store( hidden, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_DrawDots.installed( );
		}

	private:
		static void DrawDots( sdk::CHUDQuickInfo* panel, std::uint32_t colour, float alpha );

		static StockCrosshairDots* m_instance;

		static inline Hook< void( sdk::CHUDQuickInfo*, std::uint32_t, float ) > m_DrawDots;

		std::atomic_bool m_hidden{ };
		bool             m_reported{ };  // the first hidden draw was logged
	};

}
