#pragma once

#include "tier0/threads.h"
#include "typed_hook.h"
#include "vstdlib/job_thread.h"

#include <atomic>
#include <cstdint>

namespace p2sr {

	// the game's functions for the event that a pool's threads sleep on, and for their queue's lock.
	struct worker_event_functions_t {
		function_pointer_t< bool( sdk::CThreadEvent* event ) > m_set{ };
		function_pointer_t< bool( sdk::CThreadEvent* event ) > m_reset{ };
		function_pointer_t< void( sdk::CThreadMutex* mutex ) > m_lock{ };
		function_pointer_t< void( sdk::CThreadMutex* mutex ) > m_unlock{ };

		bool found( ) const noexcept {
			return m_set && m_reset && m_lock && m_unlock;
		}
	};

	// wakes all the threads that sleep until there is a job in their queue.
	void wake_threads( sdk::job_queue_t& queue, int threads, const worker_event_functions_t& functions );

	// lets them sleep again, unless there is a job by now.
	void let_threads_sleep( sdk::job_queue_t& queue, const worker_event_functions_t& functions );

	// wake_workers: a pool's threads pause as soon as the game asks for it (docs/re/loads.md, "The threads that sleep
	// through a pause"). on Linux a thread without a job sleeps for 100 ms at a time and looks only in between, and
	// whoever pauses the pool waits for that. each level load does so 7 or 8 times, an instant savestate 4 times.
	class WakeWorkers {
	public:
		WakeWorkers( ) = default;
		~WakeWorkers( );
		WakeWorkers( const WakeWorkers& )            = delete;
		WakeWorkers& operator=( const WakeWorkers& ) = delete;

		// false, changing nothing, when the pools aren't the ones we know. Windows' threads wake up by themselves.
		bool install( );
		void remove( );

		void set_enabled( bool enabled ) noexcept {
			m_enabled.store( enabled, std::memory_order_relaxed );
		}

		bool installed( ) const noexcept {
			return m_SuspendExecution.installed( );
		}

		// pauses it woke the threads for so far.
		std::uint64_t pause_count( ) const noexcept {
			return m_pauses.load( std::memory_order_relaxed );
		}

	private:
		static int SuspendExecution( sdk::CThreadPool* pool );

		static WakeWorkers* m_instance;

		static inline Hook< int( sdk::CThreadPool* pool ) > m_SuspendExecution;

		worker_event_functions_t     m_functions;
		std::atomic_bool             m_enabled{ };
		std::atomic< std::uint64_t > m_pauses{ };
	};

}
