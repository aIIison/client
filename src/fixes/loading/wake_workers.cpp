#include "wake_workers.h"

namespace p2sr {

	WakeWorkers* WakeWorkers::m_instance{ };

	// one Set wakes one thread. until it is asked to pause, a woken one finds the event set and no job, and looks again.
	void wake_threads( sdk::job_queue_t& queue, int threads, const worker_event_functions_t& functions ) {
		for( int thread = 0; thread < threads; ++thread )
			functions.m_set( &queue.m_filled );
	}

	// the game sets the event with a queue's first job and resets it with the last, both under this lock.
	void let_threads_sleep( sdk::job_queue_t& queue, const worker_event_functions_t& functions ) {
		functions.m_lock( &queue.m_mutex );

		if( !queue.m_count )
			functions.m_reset( &queue.m_filled );

		functions.m_unlock( &queue.m_mutex );
	}

	WakeWorkers::~WakeWorkers( ) {
		remove( );
	}

	bool WakeWorkers::install( ) {
		using pool_t = sdk::CThreadPool;

		// the pools, their threads and the queue look the way we know them.
		if( m_instance || !pool_t::thread_sleep.find( ) || !pool_t::take_job.find( ) )
			return false;

		m_functions = { &sdk::CThreadEvent::Set, &sdk::CThreadEvent::Reset, &sdk::CThreadMutex::Lock, &sdk::CThreadMutex::Unlock };
		if( !m_functions.found( ) )
			return false;

		// every pause of every pool goes through this one function.
		m_pauses.store( 0, std::memory_order_relaxed );
		m_instance = this;

		if( m_SuspendExecution.install< &SuspendExecution >( &pool_t::SuspendExecution ) )
			return true;

		m_instance = nullptr;
		return false;
	}

	void WakeWorkers::remove( ) {
		m_enabled.store( false, std::memory_order_relaxed );
		if( m_instance != this )
			return;

		m_SuspendExecution.remove( );
		m_instance = nullptr;
	}

	int WakeWorkers::SuspendExecution( sdk::CThreadPool* pool ) {
		WakeWorkers* const fix     = m_instance;
		const int          threads = pool->m_threads.m_Size;

		if( !fix || !fix->m_enabled.load( std::memory_order_relaxed ) || threads <= 0 )
			return m_SuspendExecution.original( pool );

		// a pool's threads share one queue.
		sdk::job_queue_t& queue = *pool->m_threads.m_pMemory[ 0 ]->m_shared_queue;
		wake_threads( queue, threads, fix->m_functions );

		const int result = m_SuspendExecution.original( pool );
		let_threads_sleep( queue, fix->m_functions );
		fix->m_pauses.fetch_add( 1, std::memory_order_relaxed );

		return result;
	}

}
