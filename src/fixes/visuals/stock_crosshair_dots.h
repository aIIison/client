#pragma once

#include "client/hud.h"
#include "component.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// hides the stock crosshair's dots while a custom one is drawn in their place, or the crosshair is off (docs/re/crosshair.md). the
	// quickinfo panel draws its four dots and the centre one through a helper of its own, which is detoured and
	// returns at once while hidden. the portal brackets are CrosshairScale's (set_hide_brackets). game thread only.
	class StockCrosshairDots : public SelfAdding< StockCrosshairDots, Component > {
	public:
		StockCrosshairDots( );
		~StockCrosshairDots( ) override;

		void install( ) override;
		void remove( ) override;

		void set_hidden( bool hidden ) noexcept {
			m_hidden.store( hidden, std::memory_order_relaxed );
		}

	private:
		static void DrawDots( sdk::CHUDQuickInfo* panel, std::uint32_t colour, float alpha );

		static StockCrosshairDots* m_instance;

		static inline Hook< void( sdk::CHUDQuickInfo*, std::uint32_t, float ) > m_DrawDots;

		std::atomic_bool m_hidden{ };
		bool             m_reported{ };  // the first hidden draw was logged
	};

}
