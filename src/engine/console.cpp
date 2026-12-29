#include "console.h"

#include "os.h"
#include "tier0/dbg.h"

#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

namespace p2sr {

	namespace {

		// what console_connect was given. a worker thread can print while the game thread connects, so it is atomic.
		std::atomic< msg_fn_t > g_msg{ };

		void emit_now( const char* text ) {
			if( const msg_fn_t msg = g_msg.load( std::memory_order_acquire ) )
				msg( "%s", text );

			os::debug_print( text );
		}

		// tier0's console spew is not safe to call while the main thread prints, so text from worker threads waits here
		// until the main thread prints it.
		std::mutex                 g_pending_mutex;
		std::vector< std::string > g_pending;
		std::atomic_bool           g_waiting{ };      // something is in g_pending
		std::uint32_t              g_main_thread{ };  // 0 until console_connect

		// Client details; read from any thread.
		std::atomic_bool g_details{ };

		bool on_main_thread( ) noexcept {
			return g_main_thread == 0 || os::current_thread_id( ) == g_main_thread;
		}

		void emit( const char* text ) {
			if( on_main_thread( ) ) {
				emit_now( text );
				return;
			}

			const std::lock_guard lock{ g_pending_mutex };
			g_pending.emplace_back( text );
			g_waiting.store( true, std::memory_order_relaxed );
		}

		void print_arguments( const char* format, va_list arguments ) {
			char buffer[ 4096 ];
			std::vsnprintf( buffer, sizeof( buffer ), format, arguments );
			emit( buffer );
		}

	}

	void console_connect( const Module& tier0 ) noexcept {
		console_connect( sdk::Msg.in( tier0 ) );
	}

	void console_connect( msg_fn_t msg ) noexcept {
		g_msg.store( msg, std::memory_order_release );
		g_main_thread = os::current_thread_id( );
	}

	void console_flush( ) {
		if( !g_waiting.load( std::memory_order_relaxed ) || !on_main_thread( ) )
			return;

		// the text is taken out under the lock and printed after it, so no worker waits for the printing.
		std::vector< std::string > pending;
		{
			const std::lock_guard lock{ g_pending_mutex };
			pending.swap( g_pending );
			g_waiting.store( false, std::memory_order_relaxed );
		}

		for( const std::string& text : pending )
			emit_now( text.c_str( ) );
	}

	void console_print( const char* format, ... ) {
		va_list arguments;
		va_start( arguments, format );
		print_arguments( format, arguments );
		va_end( arguments );
	}

	void console_print_line( void*, const char* line ) {
		console_print( "%s\n", line );
	}

	void set_console_details( bool shown ) noexcept {
		g_details.store( shown, std::memory_order_relaxed );
	}

	bool console_details( ) noexcept {
		return g_details.load( std::memory_order_relaxed );
	}

	void console_detail( const char* format, ... ) {
		if( !console_details( ) )
			return;

		va_list arguments;
		va_start( arguments, format );
		print_arguments( format, arguments );
		va_end( arguments );
	}

	void console_detail_line( void*, const char* line ) {
		if( console_details( ) )
			console_print( "%s\n", line );
	}

}
