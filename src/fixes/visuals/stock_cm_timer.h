#pragma once

#include "abi.h"
#include "hook.h"
#include "portal2_context.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// stock_cm_timer (#492): the game's own challenge mode timer, the
	// Portals and Time panel (CHUDChallengeStats) a challenge mode chamber
	// shows, draws only while the row is on. Its draw test is replaced: the
	// game's own test still runs every frame, as it would, and its yes is
	// turned into no while the row is off (the default). The HUD reads the
	// test every frame, so a change shows from the next one. Only this
	// client's HUD changes. Everything on the game thread.
	class StockCmTimer {
	public:
		StockCmTimer( ) = default;
		~StockCmTimer( );
		StockCmTimer( const StockCmTimer& )            = delete;
		StockCmTimer& operator=( const StockCmTimer& ) = delete;

		// replaces the panel's ShouldDraw slot; false, changing nothing, when
		// the signature isn't on this OS or doesn't match: the panel then
		// draws as the game has it.
		bool install( const portal2_modules_t& modules );
		void remove( );

		// on: the panel draws whenever the game would draw it.
		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_should_draw.installed( );
		}

		// the hooked test's answer: the game's own, kept only while the row is on.
		static bool draws( bool enabled, bool stock ) noexcept {
			return enabled && stock;
		}

	private:
		using should_draw_fn_t = bool( P2SR_THISCALL* )( void* );

		// what was last logged about a frame the game wanted the panel drawn.
		enum class seen_t : std::uint8_t {
			nothing,
			hidden,
			shown
		};

		static bool P2SR_THISCALL_HOOK ShouldDraw( void* self P2SR_EDX );

		void report( seen_t seen );

		static StockCmTimer* m_instance;

		VmtHook               m_should_draw;
		std::atomic_bool      m_enabled{ };
		std::atomic< seen_t > m_seen{ seen_t::nothing };
	};

}
