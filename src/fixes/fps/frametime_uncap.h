#pragma once

#include "address.h"
#include "hook.h"
#include "portal2_context.h"

#include <atomic>
#include <cstdint>
#include <vector>

namespace p2sr {

	// whether the frame time floor is skipped this frame: with the row on,
	// except while a load runs, where the engine's floor stays (a load's
	// uncapped frames each count as a full millisecond, as they always did).
	inline bool uncaps_frametime( bool enabled, bool loading ) noexcept {
		return enabled && !loading;
	}

	// frametime_uncap (#579): above 1000 fps the engine's Host_AccumulateTime
	// counts every frame as at least 1 ms, so the game simulates more time
	// than really passes and physics speeds up. While a level runs, a short
	// jump goes over that floor, so the frame time is the time that really
	// passed; the 100 ms ceiling stays, and below 1000 fps nothing changes.
	// What SourceAutoRecord's sar_frametime_uncap does (reference only).
	// Always on: it only makes game time follow real time. The patch goes in
	// and out from the frame event, between two engine frames, only when the
	// state changes. Everything on the game thread.
	class FrametimeUncap {
	public:
		FrametimeUncap( ) = default;
		~FrametimeUncap( );
		FrametimeUncap( const FrametimeUncap& )            = delete;
		FrametimeUncap& operator=( const FrametimeUncap& ) = delete;

		// finds the clamp and checks its floor is 1 ms; patches nothing until
		// a frame asks. false when the signature isn't on this OS or doesn't
		// match.
		bool install( const portal2_modules_t& modules );
		// puts the engine's floor back.
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return static_cast< bool >( m_site );
		}

		// the floor is skipped now.
		bool uncapped( ) const noexcept {
			return m_patch.installed( );
		}

		// once per frame on the game thread: skip the floor while a level
		// runs, put it back while a load does or the row is off. one branch
		// while nothing changes.
		void frame( bool loading );

	private:
		Address                     m_site;  // the floor's load
		std::vector< std::uint8_t > m_original;
		std::vector< std::uint8_t > m_skip;
		BytePatch                   m_patch;
		std::atomic_bool            m_enabled{ };
	};

}
