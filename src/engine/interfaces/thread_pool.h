#pragma once

#include "engine_signatures.h"
#include "interface.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	class CJob;

	// ThreadPoolStartParams_t.
	struct thread_pool_start_t {
		int           m_threads;
		int           m_distribute;  // over the processors: 0 no, 1 yes, 2 as the pool likes
		int           m_stack_size;
		int           m_priority;
		int           m_affinity[ 64 ];  // unused without its flag
		std::uint32_t m_flags;
	};

	// the public SDK's jobthread.h.
	class IThreadPool final : public Interface {
	public:
		static constexpr std::size_t stop_slot{ 5 };
		static constexpr std::size_t yield_wait_slot{ 12 };
		static constexpr std::size_t add_job_slot{ 14 };

		// name: its threads', for debuggers.
		bool Start( const thread_pool_start_t& start, const char* name ) {
			return call_virtual< bool, const thread_pool_start_t*, const char* >(
			    this, game::portal2_engine_signatures( ).thread_pool_start_slot, &start, name );
		}

		// ends its threads, once they are through with their jobs.
		bool Stop( ) {
			return call_virtual< bool, int >( this, stop_slot, -1 );
		}

		int NumThreads( ) {
			return call_virtual< int >( this, game::portal2_engine_signatures( ).thread_pool_threads_slot );
		}

		int NumIdleThreads( ) {
			return call_virtual< int >( this, game::portal2_engine_signatures( ).thread_pool_idle_threads_slot );
		}

		int SuspendExecution( ) {
			return call_virtual< int >( this, game::portal2_engine_signatures( ).thread_pool_suspend_slot );
		}

		int ResumeExecution( ) {
			return call_virtual< int >( this, game::portal2_engine_signatures( ).thread_pool_resume_slot );
		}

		int YieldWait( CJob** jobs, int count, bool wait_all, std::uint32_t timeout ) {
			return call_virtual< int, CJob**, int, bool, std::uint32_t >( this, yield_wait_slot, jobs, count, wait_all,
			                                                              timeout );
		}

		void AddJob( CJob* job ) {
			call_virtual< void, CJob* >( this, add_job_slot, job );
		}
	};

}
