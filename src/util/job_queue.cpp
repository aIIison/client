#include "job_queue.h"

// the worker thread and its queue.

namespace p2sr {
	JobQueue::~JobQueue( ) {
		stop( );
	}

	bool JobQueue::start( ) {
		if( m_thread.joinable( ) )
			return true;

		{
			const std::lock_guard lock{ m_mutex };
			m_stop = false;
		}

		m_thread = std::thread( [ this ] { worker( ); } );
		return true;
	}

	void JobQueue::stop( ) {
		if( !m_thread.joinable( ) )
			return;

		{
			const std::lock_guard lock{ m_mutex };
			m_stop = true;
		}

		m_wake.notify_all( );
		m_thread.join( );
	}

	bool JobQueue::post( job_t job ) {
		{
			const std::lock_guard lock{ m_mutex };

			if( !m_thread.joinable( ) || m_stop )
				return false;

			m_jobs.push_back( std::move( job ) );
		}

		m_wake.notify_one( );
		return true;
	}

	void JobQueue::flush( ) {
		std::unique_lock lock{ m_mutex };
		m_idle.wait( lock, [ this ] { return ( m_jobs.empty( ) && !m_busy ) || !m_thread.joinable( ); } );
	}

	void JobQueue::worker( ) {
		std::unique_lock lock{ m_mutex };

		while( true ) {
			// sleep until there is a job; when told to stop, only once none is left.
			m_wake.wait( lock, [ this ] { return m_stop || !m_jobs.empty( ); } );

			if( m_jobs.empty( ) && m_stop )
				break;

			job_t job = std::move( m_jobs.front( ) );
			m_jobs.pop_front( );
			m_busy = true;

			// run it without the lock, so others can post meanwhile.
			lock.unlock( );
			job( );
			lock.lock( );
			m_busy = false;

			if( m_jobs.empty( ) )
				m_idle.notify_all( );
		}

		m_idle.notify_all( );
	}
}
