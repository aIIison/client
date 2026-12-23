#pragma once

#include "precise_wait.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// what the presenting thread tells Low latency's pacing
	// (fixes/latency/latency_pacer.h) about each Present of the game's device: how long
	// DXVK's Present held it, and when it returned. DXVK's Present waits there
	// while its queue of frames is full, so a long Present means the frames
	// back up behind the GPU or the display, and the game thread then waits
	// for the presenting thread after it read its input.
	//
	// the render hook times a Present only while m_enabled is set: nothing is
	// read or stored with Low latency off. the presenting thread also raises
	// its own priority while m_raise_priority is set (os/precise_wait.h).
	struct present_timing_t {
		std::atomic_bool             m_enabled{ };
		std::atomic_bool             m_raise_priority{ };
		std::atomic< std::uint32_t > m_presents{ };     // Presents timed so far
		std::atomic< std::int64_t >  m_held_ns{ };      // the last one's time inside DXVK's Present
		std::atomic< std::int64_t >  m_returned_ns{ };  // when it returned, steady clock
	};

	// the presenting thread's side, called around the device's own Present.
	class PresentTimer {
	public:
		// before the original Present: whether this one is timed.
		bool begin( present_timing_t* timing ) noexcept {
			m_timing = timing && timing->m_enabled.load( std::memory_order_relaxed ) ? timing : nullptr;
			update_priority( timing );

			if( m_timing )
				m_called = os::wait_clock_t::now( );

			return m_timing != nullptr;
		}

		// after it returned.
		void end( ) noexcept {
			if( !m_timing )
				return;

			const os::wait_clock_t::time_point returned = os::wait_clock_t::now( );
			m_timing->m_held_ns.store(
			    std::chrono::duration_cast< os::wait_duration_t >( returned - m_called ).count( ),
			    std::memory_order_relaxed );
			m_timing->m_returned_ns.store(
			    std::chrono::duration_cast< os::wait_duration_t >( returned.time_since_epoch( ) ).count( ),
			    std::memory_order_relaxed );
			m_timing->m_presents.fetch_add( 1, std::memory_order_release );
		}

	private:
		// the presenting thread is the one that calls Present; it can change
		// (mat_queue_mode), so each thread keeps its own priority state.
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
		}

		present_timing_t*            m_timing{ };
		os::wait_clock_t::time_point m_called{ };
	};
}
