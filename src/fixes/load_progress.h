#pragma once

#include "load_hooks.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// whether a progress update at now_ms may repaint the loading screen when
	// the last allowed one was at last_ms; max_per_second 0 lets every one
	// through, and so does the first one ever (last_ms < 0). a load's first
	// update comes long after the last load's final one, so the loading
	// screen still shows at once.
	bool progress_repaint_due( double now_ms, double last_ms, int max_per_second ) noexcept;

	// load_progress_fps: CEngineVGui::UpdateProgressBar repaints the loading
	// screen, and presents it, whenever the load reaches a new stage, and
	// within one stage once 50 ms have passed (docs/re/loads.md). each repaint is a
	// whole frame through the renderer while the load waits for it. this caps
	// the repaints at the row's rate as the load hooks' progress filter
	// (frontend/load_hooks.h, which own the method's slot): the updates in
	// between return at once, and the next one that repaints shows the
	// newest progress.
	class LoadProgress {
	public:
		~LoadProgress( );

		// false without the load hooks.
		bool install( LoadHooks* hooks );
		void remove( );

		// repaints per second while loading; 0 is the stock rate.
		void set_max_fps( int max_per_second ) noexcept {
			m_max_fps.store( max_per_second, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_hooks != nullptr;
		}

		std::uint64_t painted_count( ) const noexcept {
			return m_painted.load( std::memory_order_relaxed );
		}

		std::uint64_t skipped_count( ) const noexcept {
			return m_skipped.load( std::memory_order_relaxed );
		}

	private:
		static bool due( void* context, std::int32_t stage );

		LoadHooks*                   m_hooks{ };
		std::atomic_int              m_max_fps{ };
		double                       m_last_ms{ -1.0 };
		std::atomic< std::uint64_t > m_painted{ };
		std::atomic< std::uint64_t > m_skipped{ };
	};

}
