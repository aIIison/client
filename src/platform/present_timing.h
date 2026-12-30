#pragma once

#include "precise_wait.h"

#include <atomic>
#include <cstdint>

namespace p2sr {
	// what the presenting thread tells the frame limiter about the Presents of the game's
	// device, and what it asks of that thread.
	struct present_timing_t {
		std::atomic_bool            m_enabled{ };          // only then is a Present's time kept
		std::atomic_bool            m_raise_priority{ };   // of the presenting thread
		std::atomic_bool            m_priority_raised{ };  // and the system did it
		std::atomic< std::int64_t > m_returned_ns{ };      // when the last one returned, steady clock
	};

	// the presenting thread's side, called around the device's own Present.
	class PresentTimer {
	public:
		explicit PresentTimer( present_timing_t* timing ) noexcept : m_timing{ timing } {
			update_priority( timing );
		}

		// after the Present returned.
		void end( ) noexcept {
			if( m_timing && m_timing->m_enabled.load( std::memory_order_relaxed ) )
				m_timing->m_returned_ns.store( os::steady_ns( ), std::memory_order_relaxed );
		}

	private:
		// which thread presents can change (mat_queue_mode), so each keeps its own priority
		// state.
		static void update_priority( present_timing_t* timing ) noexcept {
			thread_local os::thread_priority_t priority{ };
			thread_local bool                  raised{ };

			const bool wanted = timing && timing->m_raise_priority.load( std::memory_order_relaxed );
			if( wanted == raised )
				return;

			if( wanted )
				priority = os::raise_thread_priority( );
			else
				os::restore_thread_priority( priority );

			raised = wanted;

			if( timing )
				timing->m_priority_raised.store( wanted && priority.m_raised, std::memory_order_relaxed );
		}

		present_timing_t* m_timing;
	};
}
