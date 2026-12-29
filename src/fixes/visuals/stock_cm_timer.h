#pragma once

#include "client/hud.h"
#include "feature.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// stock_cm_timer: the game's own Portals and Time panel (CHUDChallengeStats) in challenge mode draws
	// only while the row is on, which it isn't by default. the game's own draw test still runs every frame,
	// and its yes becomes a no while the row is off. only this client's HUD changes. game thread only.
	class StockCmTimer : public Feature< StockCmTimer > {
	public:
		StockCmTimer( );
		~StockCmTimer( ) override;

		// replaces the panel's ShouldDraw slot.
		void install( ) override;
		void remove( ) override;

		// the hooked test's answer.
		static bool draws( bool enabled, bool stock ) noexcept {
			return enabled && stock;
		}

	private:
		// what was last logged about a frame the game wanted the panel drawn.
		enum class seen_t : std::uint8_t {
			nothing,
			hidden,
			shown
		};

		static bool ShouldDraw( sdk::CHUDChallengeStats* panel );

		// logs what happens to a panel the game wants drawn, once each time that changes. the game tests
		// read it.
		void log_seen( seen_t seen );

		static StockCmTimer* m_instance;

		static inline Hook< bool( sdk::CHUDChallengeStats* ) > m_ShouldDraw;

		std::atomic< seen_t > m_seen{ seen_t::nothing };
	};

}
