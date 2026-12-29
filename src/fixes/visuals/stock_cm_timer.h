#pragma once

#include "client/hud.h"
#include "portal2_context.h"
#include "typed_hook.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// stock_cm_timer: the game's own Portals and Time panel (CHUDChallengeStats) in challenge mode draws
	// only while the row is on, which it isn't by default. the game's own draw test still runs every frame,
	// and its yes becomes a no while the row is off. only this client's HUD changes. game thread only.
	class StockCmTimer {
	public:
		StockCmTimer( ) = default;
		~StockCmTimer( );
		StockCmTimer( const StockCmTimer& )            = delete;
		StockCmTimer& operator=( const StockCmTimer& ) = delete;

		// replaces the panel's ShouldDraw slot. false, changing nothing, when the signature isn't on this
		// OS or doesn't match, and then the panel draws as the game has it.
		bool install( const portal2_modules_t& modules );
		void remove( );

		// on: the panel draws whenever the game would draw it.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_ShouldDraw.installed( );
		}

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
		void report( seen_t seen );

		static StockCmTimer* m_instance;

		static inline Hook< bool( sdk::CHUDChallengeStats* ) > m_ShouldDraw;

		std::atomic_bool      m_enabled{ };
		std::atomic< seen_t > m_seen{ seen_t::nothing };
	};

}
