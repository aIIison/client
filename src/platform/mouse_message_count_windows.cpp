#include "mouse_message_count.h"

#include "frame_metrics.h"

#include <windows.h>

#include <atomic>

namespace p2sr {
	namespace {
		// the trace the hook counts into; one hook at a time.
		std::atomic< FrameMetrics* > g_metrics{ };

		bool mouse_message( const MSG& message ) noexcept {
			return message.message == WM_INPUT ||
			       ( message.message >= WM_MOUSEFIRST && message.message <= WM_MOUSELAST );
		}

		// every message the game thread takes from its queue with PeekMessage or GetMessage; a
		// peek that leaves it there doesn't count.
		LRESULT CALLBACK count_message( int code, WPARAM removed, LPARAM message ) {
			FrameMetrics* metrics = g_metrics.load( std::memory_order_relaxed );
			if( metrics && code == HC_ACTION && removed == PM_REMOVE &&
			    mouse_message( *reinterpret_cast< const MSG* >( message ) ) )
				metrics->record_mouse_message( );

			return CallNextHookEx( nullptr, code, removed, message );
		}
	}

	MouseMessageCount::~MouseMessageCount( ) {
		stop( );
	}

	bool MouseMessageCount::start( FrameMetrics* metrics ) {
		if( m_hook )
			return true;

		if( !metrics )
			return false;

		g_metrics.store( metrics, std::memory_order_relaxed );

		// a hook on this thread alone, in this process: no DLL is injected anywhere.
		m_hook = SetWindowsHookExW( WH_GETMESSAGE, &count_message, nullptr, GetCurrentThreadId( ) );
		if( !m_hook )
			g_metrics.store( nullptr, std::memory_order_relaxed );

		return m_hook != nullptr;
	}

	void MouseMessageCount::stop( ) {
		if( !m_hook )
			return;

		UnhookWindowsHookEx( static_cast< HHOOK >( m_hook ) );
		m_hook = nullptr;
		g_metrics.store( nullptr, std::memory_order_relaxed );
	}
}
