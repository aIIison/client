#include "precise_wait.h"

#include <windows.h>

namespace p2sr::os {
	namespace {
		// Windows 10 1803 and later; older SDKs don't name it.
		constexpr DWORD high_resolution_timer{ 0x00000002 };  // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
	}

	PreciseWait::~PreciseWait( ) {
		close( );
	}

	bool PreciseWait::open( ) {
		if( m_timer )
			return true;

		// a high-resolution timer wakes within tens of microseconds and
		// doesn't depend on timeBeginPeriod, which Windows 11 may ignore for
		// a window that isn't visible.
		m_timer = CreateWaitableTimerExW( nullptr, nullptr, high_resolution_timer, TIMER_ALL_ACCESS );
		return m_timer != nullptr;
	}

	void PreciseWait::close( ) {
		if( m_timer )
			CloseHandle( m_timer );

		m_timer = nullptr;
	}

	void PreciseWait::until( wait_clock_t::time_point deadline ) noexcept {
		wait_clock_t::time_point now = wait_clock_t::now( );
		if( now >= deadline )
			return;

		const wait_clock_t::time_point wake = deadline - m_margin.m_value;
		if( m_timer && wake > now ) {
			// a relative due time, in 100 ns units.
			LARGE_INTEGER due{ };
			due.QuadPart = -static_cast< LONGLONG >( ( wake - now ).count( ) / 100 );

			const bool set = due.QuadPart < 0 && SetWaitableTimerEx( m_timer, &due, 0, nullptr, nullptr, nullptr, 0 );
			if( set && WaitForSingleObject( m_timer, INFINITE ) == WAIT_OBJECT_0 ) {
				now = wait_clock_t::now( );
				m_margin.observe( now > wake ? now - wake : wait_duration_t{ } );
			}
		}

		// the last stretch.
		while( wait_clock_t::now( ) < deadline )
			spin_pause( );
	}

	void spin_pause( ) noexcept {
		YieldProcessor( );
	}

	thread_priority_t raise_thread_priority( ) noexcept {
		thread_priority_t priority{ };
		const HANDLE      thread = GetCurrentThread( );

		priority.m_previous = GetThreadPriority( thread );
		if( priority.m_previous == THREAD_PRIORITY_ERROR_RETURN || priority.m_previous >= THREAD_PRIORITY_ABOVE_NORMAL )
			return priority;

		priority.m_raised = SetThreadPriority( thread, THREAD_PRIORITY_ABOVE_NORMAL ) != FALSE;
		return priority;
	}

	void restore_thread_priority( const thread_priority_t& priority ) noexcept {
		if( priority.m_raised )
			SetThreadPriority( GetCurrentThread( ), priority.m_previous );
	}
}
