#pragma once

#include "exported.h"
#include "game_modules.h"
#include "interface.h"
#include "linux_build.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

// vstdlib's thread pool and its jobs (the public SDK's jobthread.h).
namespace p2sr::sdk {

	// a job, as CMaterialSystem::EndFrame makes and waits for one. MSVC and GCC lay it out differently, and only GCC's
	// build does it with the fields themselves (docs/re/fixes.md, "The layout").
	class CJob final : public Interface {
	public:
		// a CFunctorJob, the kind EndFrame makes.
		static constexpr std::size_t size{ os::linux_build ? 0x90 : 0x44 };

		union {
			Virtual< int( ), 0 > AddRef;
			Virtual< int( ), 1 > Release;
		};

		// the CThreadEvent set when the job has finished.
		void* m_CompleteEvent( ) noexcept {
			return &field< std::uint8_t >( complete_event_offset );
		}

		// MSVC's build: marks it as one that always goes through the pool's queue.
		void set_queue_flag( ) noexcept {
			field< std::uint8_t >( flags_offset ) |= JF_QUEUE;
		}

		// GCC's build: whether it has still to finish.
		bool waiting( ) noexcept {
			const std::int32_t status = field< std::int32_t >( status_offset );

			return status == JOB_STATUS_PENDING || status == JOB_STATUS_INPROGRESS || status == JOB_STATUS_UNSERVICED;
		}

		// GCC's build: what EndFrame writes into a new job, whose memory is zeroed, before its event's constructor.
		void set_first_fields( ) noexcept {
			field< std::int32_t >( reference_count_offset ) = 1;
			field< std::int32_t >( status_offset )          = JOB_STATUS_UNSERVICED;
			field< std::int32_t >( priority_offset )        = JP_NORMAL;

			// the thread pool's bookkeeping.
			field< std::uint16_t >( service_thread_offset ) = 0xff00;
			field< std::uint32_t >( queue_place_offset )    = 0xffffffff;
		}

		// GCC's build: and after it.
		void set_functor( void* vtable, void* secondary_vtable, void* functor ) noexcept {
			field< void* >( 0 )               = vtable;
			field< void* >( sizeof( void* ) ) = secondary_vtable;
			field< void* >( functor_offset )  = functor;
			field< bool >( done_offset )      = false;
		}

	private:
		static constexpr std::ptrdiff_t complete_event_offset{ 0x28 };

		// MSVC's build.
		static constexpr std::ptrdiff_t flags_offset{ 0x1c };
		static constexpr std::uint8_t   JF_QUEUE{ 8 };

		// GCC's build.
		static constexpr std::ptrdiff_t reference_count_offset{ 0x08 };
		static constexpr std::ptrdiff_t status_offset{ 0x0c };
		static constexpr std::ptrdiff_t priority_offset{ 0x10 };
		static constexpr std::ptrdiff_t service_thread_offset{ 0x1c };
		static constexpr std::ptrdiff_t queue_place_offset{ 0x20 };
		static constexpr std::ptrdiff_t functor_offset{ 0x7c };
		static constexpr std::ptrdiff_t done_offset{ 0x80 };

		static constexpr std::int32_t JP_NORMAL{ 1 };
		static constexpr std::int32_t JOB_STATUS_PENDING{ 1 };
		static constexpr std::int32_t JOB_STATUS_INPROGRESS{ 2 };
		static constexpr std::int32_t JOB_STATUS_UNSERVICED{ 4 };
	};
	static_assert( sizeof( CJob ) == 1, "nothing may stand before a Virtual" );

	// ThreadPoolStartParams_t.
	struct thread_pool_start_t {
		int           m_threads;
		int           m_distribute;  // over the processors: 0 no, 1 yes, 2 as the pool likes
		int           m_stack_size;
		int           m_priority;
		int           m_affinity[ 64 ];  // unused without its flag
		std::uint32_t m_flags;
	};

	class IThreadPool final : public Interface {
	public:
		union {
			// name: its threads', for debuggers.
			Virtual< bool( const thread_pool_start_t& start, const char* name ), 3, on_linux( 23 ) > Start;

			// ends its threads, once they are through with their jobs. -1: however long that takes.
			Virtual< bool( int timeout ), 5 > Stop;

			Virtual< int( ), 7 >  NumThreads;
			Virtual< int( ), 8 >  NumIdleThreads;
			Virtual< int( ), 9 >  SuspendExecution;
			Virtual< int( ), 10 > ResumeExecution;

			Virtual< int( CJob** jobs, int count, bool wait_all, std::uint32_t timeout ), 12 > YieldWait;

			Virtual< void( CJob* job ), 14 > AddJob;
		};
	};
	static_assert( sizeof( IThreadPool ) == 1, "nothing may stand before a Virtual" );

	// the engine's own one.
	inline constexpr ExportedGlobal< IThreadPool* > g_pThreadPool{ vstdlib, "g_pThreadPool" };

	inline constexpr Exported< Free< IThreadPool*( ) > > CreateNewThreadPool{ vstdlib, "CreateNewThreadPool" };
	inline constexpr Exported< Free< void( IThreadPool* pool ) > > DestroyThreadPool{ vstdlib, "DestroyThreadPool" };

}
