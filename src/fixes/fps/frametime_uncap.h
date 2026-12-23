#pragma once

#include "address.h"
#include "hook.h"
#include "portal2_context.h"

#include <atomic>
#include <cstdint>
#include <vector>

namespace p2sr {

	// whether this frame skips the frame time floor: with the row on, except while a load runs. there the engine's
	// floor stays, so a load's uncapped frames each count as a full millisecond, as they always did.
	inline bool uncaps_frametime( bool enabled, bool loading ) noexcept {
		return enabled && !loading;
	}

	// frametime_uncap: keeps game time equal to real time above 1000 fps (docs/re/frametime.md).
	//
	// the engine's Host_AccumulateTime counts every frame as at least 1 ms, so above 1000 fps the game simulates
	// more time than passes and physics speeds up. while a level runs, a short jump goes over that floor. the
	// 100 ms ceiling stays, and below 1000 fps nothing changes. everything on the game thread.
	class FrametimeUncap {
	public:
		FrametimeUncap( ) = default;
		~FrametimeUncap( );
		FrametimeUncap( const FrametimeUncap& )            = delete;
		FrametimeUncap& operator=( const FrametimeUncap& ) = delete;

		// finds the clamp and checks its floor is 1 ms; patches nothing until a frame asks. false when the
		// signature isn't on this OS or doesn't match.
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

		// once per frame, between two engine frames: skips the floor while a level runs, puts it back while a load
		// does or the row is off. one branch while nothing changes.
		void frame( bool loading );

	private:
		// the floor's load, its own bytes, and the jump that goes over it.
		Address                     m_site;
		std::vector< std::uint8_t > m_original;
		std::vector< std::uint8_t > m_skip;

		BytePatch        m_patch;
		std::atomic_bool m_enabled{ };
	};

}
