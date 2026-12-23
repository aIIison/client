#include "console.h"

#include "abi.h"
#include "engine_signatures.h"
#include "os.h"

#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace p2sr {

	namespace {

		struct color_t {
			std::uint8_t r;
			std::uint8_t g;
			std::uint8_t b;
			std::uint8_t a;
		};

		// console_color's colours, in its order. Portal 2's console panel colours the whole message when it is printed
		// through tier0's ConColorMsg export; the inline \x01 to \x05 codes of other Source consoles aren't parsed.
		constexpr color_t console_palette[]{
		    { 255, 255, 255, 255 },  // normal
		    { 255, 80, 80, 255 },    // red
		    { 120, 220, 120, 255 },  // green
		    { 120, 160, 255, 255 },  // blue
		    { 255, 220, 120, 255 },  // yellow
		};

		using color_msg_fn_t = void( P2SR_CDECL* )( const color_t&, const char*, ... );

		// tier0's spew exports, found by console_connect. a worker thread can print while the game thread connects, so
		// they are atomic.
		std::atomic< color_msg_fn_t > g_color_msg{ };
		std::atomic< msg_fn_t >       g_msg{ };

		void emit_now( console_color color, const char* text ) {
			const msg_fn_t       msg       = g_msg.load( std::memory_order_acquire );
			const color_msg_fn_t color_msg = g_color_msg.load( std::memory_order_acquire );

			if( color != console_color::normal && color_msg )
				color_msg( console_palette[ static_cast< std::size_t >( color ) - 1 ], "%s", text );
			else if( msg )
				msg( "%s", text );

			os::debug_print( text );
		}

		using pending_text_t = std::pair< console_color, std::string >;

		// tier0's console spew is not safe to call while the main thread prints, so text from worker threads waits here
		// until the main thread prints it.
		std::mutex                    g_pending_mutex;
		std::vector< pending_text_t > g_pending;
		std::atomic_bool              g_waiting{ };      // something is in g_pending
		std::uint32_t                 g_main_thread{ };  // 0 until console_connect

		// Show client details; read from any thread.
		std::atomic_bool g_details{ };

		bool on_main_thread( ) noexcept {
			return g_main_thread == 0 || os::current_thread_id( ) == g_main_thread;
		}

		void emit( console_color color, const char* text ) {
			if( on_main_thread( ) ) {
				emit_now( color, text );
				return;
			}

			const std::lock_guard lock{ g_pending_mutex };
			g_pending.emplace_back( color, text );
			g_waiting.store( true, std::memory_order_relaxed );
		}

		void print_arguments( const char* format, va_list arguments ) {
			char buffer[ 4096 ];
			std::vsnprintf( buffer, sizeof( buffer ), format, arguments );
			emit( console_color::normal, buffer );
		}

	}

	void console_connect( const Module& tier0 ) noexcept {
		// ConColorMsg's mangled name differs per OS; Msg has C linkage on both.
		const char* const color_msg_name = game::portal2_engine_signatures( ).con_color_msg_export;
		g_color_msg.store( tier0.export_function< color_msg_fn_t >( color_msg_name ), std::memory_order_release );

		console_connect( tier0.export_function< msg_fn_t >( "Msg" ) );
	}

	void console_connect( msg_fn_t msg ) noexcept {
		g_msg.store( msg, std::memory_order_release );
		g_main_thread = os::current_thread_id( );
	}

	void console_flush( ) {
		if( !g_waiting.load( std::memory_order_relaxed ) || !on_main_thread( ) )
			return;

		// the text is taken out under the lock and printed after it, so no worker waits for the printing.
		std::vector< pending_text_t > pending;
		{
			const std::lock_guard lock{ g_pending_mutex };
			pending.swap( g_pending );
			g_waiting.store( false, std::memory_order_relaxed );
		}

		for( const auto& [ color, text ] : pending )
			emit_now( color, text.c_str( ) );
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
