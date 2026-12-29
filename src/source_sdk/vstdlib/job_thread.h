#pragma once

#include "class_vmt.h"
#include "exported.h"
#include "function.h"
#include "game_modules.h"
#include "interface.h"
#include "linux_build.h"
#include "signature.h"
#include "tier0/threads.h"
#include "tier1/utl_containers.h"
#include "virtual.h"

#include <cstddef>
#include <cstdint>

// vstdlib's thread pool and its jobs (the public SDK's jobthread.h).
namespace p2sr::sdk {

	// a job, as CMaterialSystem::EndFrame makes and waits for one. MSVC and GCC lay it out differently, and only GCC's
	// build does it with the fields themselves (docs/re/fixes.md, "What EndFrame uses").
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
			return &field< std::uint8_t >( 0x28 );
		}

		// MSVC's build: marks it as one that always goes through the pool's queue.
		void set_queue_flag( ) noexcept {
			field< std::uint8_t >( 0x1c ) |= JF_QUEUE;
		}

		// whether it has still to finish.
		bool waiting( ) noexcept {
			const std::int32_t status = field< std::int32_t >( 0x0c );

			return status == JOB_STATUS_PENDING || status == JOB_STATUS_INPROGRESS || status == JOB_STATUS_UNSERVICED;
		}

		// GCC's build: what EndFrame writes into a new job, whose memory is zeroed, before its event's constructor.
		void set_first_fields( ) noexcept {
			field< std::int32_t >( 0x08 ) = 1;
			field< std::int32_t >( 0x0c ) = JOB_STATUS_UNSERVICED;
			field< std::int32_t >( 0x10 ) = JP_NORMAL;

			// the thread pool's bookkeeping.
			field< std::uint16_t >( 0x1c ) = 0xff00;
			field< std::uint32_t >( 0x20 ) = 0xffffffff;
		}

		// GCC's build: and after it. its second VMT comes after the eight functions of the first and two more words.
		void set_functor( void** functor_job_vmt, void* functor ) noexcept {
			field< void* >( 0 )               = functor_job_vmt;
			field< void* >( sizeof( void* ) ) = functor_job_vmt + 10;
			field< void* >( 0x7c )            = functor;
			field< bool >( 0x80 )             = false;
		}

	private:
		static constexpr std::uint8_t JF_QUEUE{ 8 };

		static constexpr std::int32_t JP_NORMAL{ 1 };
		static constexpr std::int32_t JOB_STATUS_PENDING{ 1 };
		static constexpr std::int32_t JOB_STATUS_INPROGRESS{ 2 };
		static constexpr std::int32_t JOB_STATUS_UNSERVICED{ 4 };
	};
	static_assert( sizeof( CJob ) == 1, "nothing may stand before a Virtual" );

	// a job that runs a functor.
	class CFunctorJob {
	public:
		// its constructor, which GCC has inside EndFrame.
		static inline Method< CJob*( void* memory, void* functor, const char* description ) > construct{
		    material_system,
		    "55 8B EC 53 56 8B F1 B9",
		    nullptr,
		};

		static inline VMT< CJob > vmt{ material_system, "CFunctorJob" };
	};

	// a yes, a no, or as the other side likes (basetypes.h).
	enum ThreeState_t : int {
		TRS_FALSE = 0,
		TRS_TRUE  = 1,
		TRS_NONE  = 2,
	};

	inline constexpr std::size_t TP_MAX_POOL_THREADS{ 64 };

	struct ThreadPoolStartParams_t {
		int           nThreads;
		ThreeState_t  fDistribute;  // over the processors
		int           nStackSize;
		int           iThreadPriority;
		int           iAffinityTable[ TP_MAX_POOL_THREADS ];
		std::uint32_t bIOThreads        : 1;
		std::uint32_t bUseAffinityTable : 1;
	};
	static_assert( offsetof( ThreadPoolStartParams_t, iAffinityTable ) == 0x10, "ThreadPoolStartParams_t ABI changed" );
	static_assert( sizeof( ThreadPoolStartParams_t ) == 0x114, "ThreadPoolStartParams_t ABI changed" );

	class IThreadPool final : public Interface {
	public:
		union {
			// name: its threads', for debuggers.
			Virtual< bool( const ThreadPoolStartParams_t& start, const char* name ), 3, 23 > Start;

			// ends its threads, once they are through with their jobs. -1: however long that takes.
			Virtual< bool( int timeout ), 5 > Stop;

			Virtual< int( ), 7 >  NumThreads;
			Virtual< int( ), 8 >  NumIdleThreads;
			Virtual< int( ), 9 >  SuspendExecution;
			Virtual< int( ), 10 > ResumeExecution;

			Virtual< int( CJob** jobs, int count, bool wait_all, std::uint32_t timeout ), 11, 12 > YieldWait;

			Virtual< void( CJob* job ), 14 > AddJob;
		};
	};
	static_assert( sizeof( IThreadPool ) == 1, "nothing may stand before a Virtual" );

	// the engine's own one.
	inline constexpr ExportedGlobal< IThreadPool* > g_pThreadPool{ vstdlib, "g_pThreadPool" };

	inline Export< IThreadPool*( ) >           CreateNewThreadPool{ vstdlib, "CreateNewThreadPool" };
	inline Export< void( IThreadPool* pool ) > DestroyThreadPool{ vstdlib, "DestroyThreadPool" };

	// -- GCC's build: what a pool's threads sleep on (docs/re/loads.md, "The threads that sleep through a pause") --

	// the jobs that wait for one of a pool's threads.
	struct job_queue_t {
		std::uint8_t m_unknown_0000[ 0x80 ];
		int          m_count;
		int          m_limit;
		CThreadMutex m_mutex;
		std::uint8_t m_unknown_0089[ 0x23 ];  // the rest of it
		CThreadEvent m_filled;                // set while there are jobs
	};

	class CJobThread {
	public:
		std::uint8_t m_unknown_0000[ 0x2c0 ];
		job_queue_t* m_shared_queue;  // its pool's
	};

	// both kinds of pool, the engine's and the others.
	class CThreadPool {
	public:
		std::uint8_t              m_unknown_0000[ 0x114 ];
		CUtlVector< CJobThread* > m_threads;

		// asks every thread to pause, then waits until each has answered.
		static inline Method< int( CThreadPool* pool ) > SuspendExecution{
		    vstdlib, nullptr,
		    "55 89 E5 57 56 53 | 83 EC 28 8B 5D 08 8D 83 28 01 00 00 50 89 45 E4 E8 ? ? ? ? 8B BB 4C 01 00 00 83 C4 10 85 FF 0F 85 ? ? ? ? 8B 83 20 01 00 00 31 F6 85 C0 0F 8E ? ? ? ? 8D 74 26 00 6A 01 6A 00 6A 01 8B 83 14 01 00 00 FF 34 B0 E8" };

		// where a thread sleeps until there is a job, 100 ms at a time, and where one takes a job.
		static constexpr Signature thread_sleep{ vstdlib, nullptr, "83 EC 08 6A 64 8B 87 C0 02 00 00 05 AC 00 00 00 50 E8 ? ? ? ? 83 C4 10 84 C0 74 ? 83 EC 08 6A 00 57 E8" };
		static constexpr Signature take_job{
		    vstdlib, nullptr,
		    "55 57 56 53 83 EC 58 8B 44 24 6C 05 88 00 00 00 89 44 24 30 50 E8 ? ? ? ? 8B 44 24 70 83 C4 10 8B 80 80 00 00 00 85 C0 0F 84 ? ? ? ? 8B 7C 24 60 83 E8 01 89 87 80 00 00 00 0F 84" };
	};

	// the code of the three signatures has these numbers in it, so they don't fit a pool that looks different.
	static_assert( offsetof( job_queue_t, m_count ) == 0x80, "job_queue_t ABI changed" );
	static_assert( offsetof( job_queue_t, m_mutex ) == 0x88, "job_queue_t ABI changed" );
	static_assert( offsetof( job_queue_t, m_filled ) == 0xac, "job_queue_t ABI changed" );
	static_assert( offsetof( CJobThread, m_shared_queue ) == 0x2c0, "CJobThread ABI changed" );
	static_assert( offsetof( CThreadPool, m_threads.m_pMemory ) == 0x114, "CThreadPool ABI changed" );
	static_assert( offsetof( CThreadPool, m_threads.m_Size ) == 0x120, "CThreadPool ABI changed" );

}
