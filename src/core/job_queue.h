#pragma once

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

// one worker thread that runs jobs in the order they were posted: file
// moves, deletions and demo signatures, anything that mustn't wait on the
// game thread. Jobs posted from several places run in one order, so a
// demo's signature is always appended before the file moves (#1018).
namespace p2sr {
	class JobQueue {
	public:
		// std::function, not a plain function pointer with a context: each job
		// owns what it works on (copied when posted), and a context would
		// need heap storage for it.
		using job_t = std::function< void( ) >;

		JobQueue( ) = default;
		~JobQueue( );
		JobQueue( const JobQueue& )            = delete;
		JobQueue& operator=( const JobQueue& ) = delete;

		// starts the thread; true when it runs.
		bool start( );

		// runs every job posted so far, then ends the thread.
		void stop( );

		bool running( ) const noexcept {
			return m_thread.joinable( );
		}

		// false when the queue doesn't run: the job wasn't taken.
		bool post( job_t job );

		// waits until every job posted so far ran.
		void flush( );

	private:
		void worker( );

		std::thread             m_thread;
		std::mutex              m_mutex;
		std::condition_variable m_wake;
		std::condition_variable m_idle;
		std::deque< job_t >     m_jobs;
		bool                    m_busy{ };
		bool                    m_stop{ };
	};
}
