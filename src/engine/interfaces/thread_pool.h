#pragma once

#include "engine_signatures.h"
#include "interface.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	class CJob;

	// the public SDK's jobthread.h.
	class IThreadPool final : public Interface {
	public:
		static constexpr std::size_t yield_wait_slot{ 12 };
		static constexpr std::size_t add_job_slot{ 14 };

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
