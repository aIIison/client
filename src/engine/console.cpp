#include "console.h"

#include "abi.h"
#include "engine_signatures.h"
#include "module.h"
#include "os.h"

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
			std::uint8_t r, g, b, a;
		};

		// Portal 2's console panel colors the whole message when printed through
		// tier0's ConColorMsg export (the same path SAR uses). the inline
		// \x01-\x05 codes used by other Source consoles are NOT parsed here.
		constexpr color_t console_palette[]{
		    { 255, 255, 255, 255 },  // normal
		    { 255, 80, 80, 255 },    // red
		    { 120, 220, 120, 255 },  // green
		    { 120, 160, 255, 255 },  // blue
		    { 255, 220, 120, 255 },  // yellow
		};

		using color_msg_fn_t = void( P2SR_CDECL* )( const color_t&, const char*, ... );
		using msg_fn_t       = void( P2SR_CDECL* )( const char*, ... );

		// tier0's file name and ConColorMsg's mangled name differ per OS; Msg has
		// C linkage on both.
		color_msg_fn_t color_msg( ) {
			static color_msg_fn_t fn = Module{ game::portal2_engine_signatures( ).tier0_module }.export_function< color_msg_fn_t >(
			    game::portal2_engine_signatures( ).con_color_msg_export );
			return fn;
		}

		msg_fn_t msg( ) {
			static msg_fn_t fn = Module{ game::portal2_engine_signatures( ).tier0_module }.export_function< msg_fn_t >( "Msg" );
			return fn;
		}

		void emit_now( console_color color, const char* text ) {
			if( color == console_color::normal ) {
				if( msg( ) )
					msg( )( "%s", text );
			} else if( color_msg( ) ) {
				color_msg( )( console_palette[ static_cast< std::size_t >( color ) - 1 ], "%s", text );
			} else if( msg( ) ) {
				msg( )( "%s", text );
			}
			os::debug_print( text );
		}

		// tier0's console spew is not safe to call while the main thread prints,
		// so text from worker threads waits here until the main thread drains it.
		std::mutex                                             g_pending_mutex;
		std::vector< std::pair< console_color, std::string > > g_pending;
		std::uint32_t                                          g_main_thread{ };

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
		}

	}

	void console_set_main_thread( ) noexcept {
		g_main_thread = os::current_thread_id( );
	}

	void console_flush( ) {
		if( !on_main_thread( ) )
			return;

		std::vector< std::pair< console_color, std::string > > pending;
		{
			const std::lock_guard lock{ g_pending_mutex };
			if( g_pending.empty( ) )
				return;
			pending.swap( g_pending );
		}

		for( const auto& [ color, text ] : pending )
			emit_now( color, text.c_str( ) );
	}

	void console_print( const char* format, ... ) {
		char    buffer[ 4096 ];
		va_list args;
		va_start( args, format );
		std::vsnprintf( buffer, sizeof( buffer ), format, args );
		va_end( args );
		emit( console_color::normal, buffer );
	}

	void console_print_color( console_color color, const char* format, ... ) {
		char    buffer[ 4096 ];
		va_list args;
		va_start( args, format );
		std::vsnprintf( buffer, sizeof( buffer ), format, args );
		va_end( args );
		emit( color, buffer );
	}

}
