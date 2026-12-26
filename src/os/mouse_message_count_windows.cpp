#include "mouse_message_count.h"

#include <windows.h>

#include <atomic>

namespace p2sr::os {

	namespace {
		// what the hook calls, and with what; one hook at a time.
		MouseMessageCount::counted_fn_t g_counted{ };
		std::atomic< void* >            g_context{ };

		bool mouse_message( const MSG& message ) noexcept {
			return message.message == WM_INPUT ||
			       ( message.message >= WM_MOUSEFIRST && message.message <= WM_MOUSELAST );
		}

		// every message the game thread takes from its queue with PeekMessage or GetMessage; a
		// peek that leaves it there doesn't count.
		LRESULT CALLBACK count_message( int code, WPARAM removed, LPARAM message ) {
			void* const context = g_context.load( std::memory_order_acquire );
			if( context && code == HC_ACTION && removed == PM_REMOVE &&
			    mouse_message( *reinterpret_cast< const MSG* >( message ) ) )
				g_counted( context );

			return CallNextHookEx( nullptr, code, removed, message );
		}
	}

	MouseMessageCount::~MouseMessageCount( ) {
		stop( );
	}

	bool MouseMessageCount::start( counted_fn_t counted, void* context ) {
		if( m_hook )
			return true;

		if( !counted || !context )
			return false;

		g_counted = counted;
		g_context.store( context, std::memory_order_release );

		// a hook on this thread alone, in this process: no DLL is injected anywhere.
		m_hook = SetWindowsHookExW( WH_GETMESSAGE, &count_message, nullptr, GetCurrentThreadId( ) );
		if( !m_hook )
			g_context.store( nullptr, std::memory_order_relaxed );

		return m_hook != nullptr;
	}

	void MouseMessageCount::stop( ) {
		if( !m_hook )
			return;

		UnhookWindowsHookEx( static_cast< HHOOK >( m_hook ) );
		m_hook = nullptr;
		g_context.store( nullptr, std::memory_order_relaxed );
	}

}
