#include "precise_wait.h"

#include <cerrno>
#include <ctime>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace p2sr::os {
	namespace {
		// libstdc++'s steady_clock is CLOCK_MONOTONIC, so its time points are
		// that clock's absolute times.
		timespec monotonic_time( wait_clock_t::time_point point ) noexcept {
			const auto since = std::chrono::duration_cast< wait_duration_t >( point.time_since_epoch( ) ).count( );
			timespec   time{ };
			time.tv_sec  = static_cast< time_t >( since / 1'000'000'000 );
			time.tv_nsec = static_cast< long >( since % 1'000'000'000 );

			return time;
		}

		// a non-null marker: clock_nanosleep needs no handle.
		int g_opened{ };
	}

	PreciseWait::~PreciseWait( ) {
		close( );
	}

	bool PreciseWait::open( ) {
		m_timer = &g_opened;
		return true;
	}

	void PreciseWait::close( ) {
		m_timer = nullptr;
	}

	void PreciseWait::until( wait_clock_t::time_point deadline ) noexcept {
		wait_clock_t::time_point now = wait_clock_t::now( );
		if( now >= deadline )
			return;

		const wait_clock_t::time_point wake = deadline - m_margin.m_value;
		if( m_timer && wake > now ) {
			const timespec time = monotonic_time( wake );
			int            result{ };

			do
				result = clock_nanosleep( CLOCK_MONOTONIC, TIMER_ABSTIME, &time, nullptr );
			while( result == EINTR );

			if( result == 0 ) {
				now = wait_clock_t::now( );
				m_margin.observe( now > wake ? now - wake : wait_duration_t{ } );
			}
		}

		// the last stretch.
		while( wait_clock_t::now( ) < deadline )
			spin_pause( );
	}

	void spin_pause( ) noexcept {
		__builtin_ia32_pause( );
	}

	// a lower nice value for this thread alone (Linux schedules threads as
	// tasks). most desktops allow it only with RLIMIT_NICE or CAP_SYS_NICE;
	// without them the thread keeps its priority.
	thread_priority_t raise_thread_priority( ) noexcept {
		thread_priority_t priority{ };
		const auto        thread = static_cast< id_t >( syscall( SYS_gettid ) );
		errno                    = 0;
		priority.m_previous      = getpriority( PRIO_PROCESS, thread );

		if( errno != 0 )
			return priority;

		priority.m_raised = setpriority( PRIO_PROCESS, thread, priority.m_previous - 1 ) == 0;
		return priority;
	}

	void restore_thread_priority( const thread_priority_t& priority ) noexcept {
		if( priority.m_raised )
			setpriority( PRIO_PROCESS, static_cast< id_t >( syscall( SYS_gettid ) ), priority.m_previous );
	}
}
