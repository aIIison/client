#include "ordered_pool.h"

#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace p2sr::run_demos {
	namespace {
		enum class state_t : std::uint8_t {
			waiting,
			worked,
			failed
		};

		// the jobs, and what the threads share about them. everything but the callbacks is under the mutex.
		struct pool_t {
			std::size_t m_count;
			std::size_t m_width;
			bool ( *m_work )( void* context, std::size_t index );
			bool ( *m_done )( void* context, std::size_t index );
			void* m_context;

			std::mutex              m_mutex{ };
			std::condition_variable m_changed{ };

			std::vector< state_t > m_states;
			std::size_t            m_next{ };      // the job that starts next
			std::size_t            m_finished{ };  // the jobs done with, in order
			bool                   m_stop{ };

			// nothing is left to start.
			bool over( ) const {
				return m_stop || m_next >= m_count;
			}

			// a worker thread: the next job as long as there is one.
			void work_on( ) {
				std::unique_lock lock{ m_mutex };

				while( true ) {
					// a job waits until it is within width of the oldest one not done yet.
					m_changed.wait( lock, [ this ] { return over( ) || m_next < m_finished + m_width; } );

					if( over( ) )
						return;

					const std::size_t index = m_next++;

					// the work itself runs beside the other threads'.
					lock.unlock( );
					const bool worked = m_work( m_context, index );
					lock.lock( );

					m_states[ index ] = worked ? state_t::worked : state_t::failed;
					m_changed.notify_all( );
				}
			}

			// the calling thread: takes the jobs in order, until one fails or the caller has enough.
			void take_in_order( ) {
				std::unique_lock lock{ m_mutex };

				while( m_finished < m_count ) {
					// the next one in order, however many after it are done.
					m_changed.wait( lock, [ this ] { return m_states[ m_finished ] != state_t::waiting; } );

					if( m_states[ m_finished ] == state_t::failed )
						break;

					lock.unlock( );
					const bool go_on = m_done( m_context, m_finished );
					lock.lock( );

					if( !go_on )
						break;

					// a place for another job.
					++m_finished;
					m_changed.notify_all( );
				}

				m_stop = true;
			}
		};
	}

	bool run_ordered( std::size_t count, std::size_t              width, bool ( *work )( void*, std::size_t ),
	                  bool ( *done )( void*, std::size_t ), void* context ) {
		pool_t pool{ };
		pool.m_count   = count;
		pool.m_width   = std::max< std::size_t >( width, 1 );
		pool.m_work    = work;
		pool.m_done    = done;
		pool.m_context = context;
		pool.m_states.assign( count, state_t::waiting );

		// no more threads than jobs.
		std::vector< std::thread > threads;

		for( std::size_t thread = 0; thread < pool.m_width && thread < count; ++thread )
			threads.emplace_back( &pool_t::work_on, &pool );

		pool.take_in_order( );

		// the jobs still running are waited for.
		pool.m_changed.notify_all( );

		for( std::thread& thread : threads )
			thread.join( );

		return pool.m_finished == count;
	}
}
