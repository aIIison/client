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

	WakeWorkers::WakeWorkers( )
	    : Feature{ "wake_workers",
	               "wake the game's worker threads when a load pauses them, instead of waiting up to 100 ms each time "
	               "until they look (Linux; Windows has no such wait)" } {
		row( "Loading", "No wait for sleeping threads",
		     "Wakes the game's worker threads when a load needs them. Windows does so by itself." );
		performance( "performance_loading" );
		goes_in( stage_t::first_frame );
	}

	WakeWorkers::~WakeWorkers( ) {
		remove( );
	}

	void WakeWorkers::install( ) {
		if( !hook( ) )
			fail( sdk::CThreadPool::SuspendExecution.signature( ).ported( )
			          ? "vstdlib's thread pools aren't the ones we know on this build; loads wait for their sleeping "
			            "threads"
			          : "not applicable here: this OS's threads answer a pause at once" );
	}

	bool WakeWorkers::hook( ) {
		using pool_t = sdk::CThreadPool;

		// the pools, their threads and the queue look the way we know them.
		if( !pool_t::thread_sleep.find( ) || !pool_t::take_job.find( ) )
			return false;

		m_functions = { &sdk::CThreadEvent::Set, &sdk::CThreadEvent::Reset, &sdk::CThreadMutex::Lock, &sdk::CThreadMutex::Unlock };
		if( !m_functions.found( ) )
			return false;

		// every pause of every pool goes through this one function.
		m_pauses.store( 0, std::memory_order_relaxed );
		m_instance = this;

		return m_SuspendExecution.install< &SuspendExecution >( &pool_t::SuspendExecution );
	}

	void WakeWorkers::remove( ) {
		if( m_instance != this )
			return;

		m_SuspendExecution.remove( );
		m_instance = nullptr;
	}

	std::string WakeWorkers::detail( ) const {
		return std::to_string( m_pauses.load( std::memory_order_relaxed ) ) + " pauses without a sleep";
	}

	int WakeWorkers::SuspendExecution( sdk::CThreadPool* pool ) {
		WakeWorkers* const fix     = m_instance;
		const int          threads = pool->m_threads.m_Size;

		if( !fix || !fix->on( ) || threads <= 0 )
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
