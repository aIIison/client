#include "bridge_logic.h"
#include "client.h"
#include "os.h"
#include "text.h"
#include "ui_backend.h"
#include "user_data.h"
#include "version.h"

#include <dlfcn.h>

#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <string>

namespace p2sr {
	namespace {
		// the user data folder this run uses: the default until start-up has
		// read -p2sr_data. a function's static, as load( ) below may log
		// before the core's globals are constructed.
		std::string& user_data_in_use( ) {
			static std::string folder = os::user_data_folder( );
			return folder;
		}

		// the engine console doesn't exist yet when the core loads, so the
		// first lines go to the boot log, <user data>/logs/p2sr.log, which
		// p2sr opened.
		void early_log( const char* format, ... ) {
			const std::string& folder = user_data_in_use( );
			if( folder.empty( ) )
				return;

			char         line[ 1024 ]{ };
			std::va_list arguments;
			va_start( arguments, format );
			const std::size_t length = os::format_log_line( line, sizeof( line ), format, arguments );
			va_end( arguments );

			os::append_file( folder + "/logs/p2sr.log", line, length );
		}

		bool has_argument( int count, char** arguments, const char* name ) {
			for( int index = 0; index < count; ++index ) {
				if( arguments[ index ] && std::strcmp( arguments[ index ], name ) == 0 )
					return true;
			}
			return false;
		}

		// what p2sr_core_start does on Windows: the client's features install
		// now, before the engine loads.
		void start_client( int count, char** arguments ) {
			const launch_options_t options = parse_launch_options( count, arguments );
			if( options.m_data && options.m_data[ 0 ] )
				user_data_in_use( ) = options.m_data;
			const std::string user_data = user_data_in_use( );
			const bool        started   = g_client.startup( { user_data.c_str( ), options.m_safe } );
			early_log( started ? "[p2sr] client started" : "[p2sr] client couldn't start: no user data folder" );
			if( !started || !has_argument( count, arguments, "-p2sr_ui_test" ) )
				return;

			// as on Windows: the UI test document, and the back buffer to
			// logs/ui_test_1.bmp and ui_test_2.bmp 5 and 50 seconds after the
			// UI starts drawing.
			g_client.ui( ).add_screen( "ui_test", "test/test.rml" );
			g_client.ui( ).open( "ui_test" );
			UiBackend::instance( ).request_capture( ( user_data + "/logs/ui_test_1.bmp" ).c_str( ), 5000 );
			UiBackend::instance( ).request_capture( ( user_data + "/logs/ui_test_2.bmp" ).c_str( ), 45000 );
		}

		// LD_PRELOAD reaches every process p2sr's command starts: the start
		// script, Steam's runtime tools, and the game. only the game binary
		// is ours to start in.
		bool in_game( ) {
			return base_name( os::executable_path( ) ) == "portal2_linux";
		}

		// takes every p2sr_core.so out of LD_PRELOAD, so what the game starts
		// (Steam helpers, xdg-open, a crash reporter) doesn't load the core.
		// entries are separated by ':' or blanks, as ld.so reads them.
		void leave_preload( ) {
			const char* current = std::getenv( "LD_PRELOAD" );
			if( !current )
				return;

			std::string kept;
			std::string entry;
			for( const char* cursor = current;; ++cursor ) {
				const char value = *cursor;
				if( value != ':' && value != ' ' && value != '\t' && value != '\0' ) {
					entry += value;
					continue;
				}

				if( !entry.empty( ) && base_name( entry ) != "p2sr_core.so" )
					kept += ( kept.empty( ) ? "" : ":" ) + entry;
				entry.clear( );
				if( value == '\0' )
					break;
			}

			if( kept.empty( ) )
				unsetenv( "LD_PRELOAD" );
			else
				setenv( "LD_PRELOAD", kept.c_str( ), 1 );
		}

		using main_fn_t = int ( * )( int, char**, char** );

		bool      g_in_game{ };
		main_fn_t g_main{ };

		// the game's main, with the client started first.
		int start_then_main( int count, char** arguments, char** environment ) {
			start_client( count, arguments );
			return g_main( count, arguments, environment );
		}

		// runs when the dynamic loader initialises the core: before
		// portal2_linux's own initialisers and main when preloaded. the
		// client can't start here: the core's own C++ globals (g_client among
		// them) may not be constructed yet, as their order against this
		// function isn't defined. it starts from __libc_start_main below.
		__attribute__( ( constructor ) ) void load( ) {
			if( !in_game( ) )
				return;

			g_in_game = true;
			leave_preload( );

			// loaded by p2sr, engine.so comes much later (LauncherMain); if
			// it is already here, something else loaded us and the log says so.
			early_log( os::find_module( "engine.so" ) ? "[p2sr] loaded after engine" : "[p2sr] loaded before engine" );
		}
	}
}

// the C library calls the program's main from here, after every library's
// initialisers ran and before main loads anything: in the game that is after
// the core's globals exist and before launcher.so and the engine load, the
// point p2sr_core_start has on Windows. preloaded, the core's definition
// comes first; it starts the client in the game and hands everything else to
// the C library's own unchanged. the init, fini and rtld_fini arguments are
// passed through as they are.
extern "C" __attribute__( ( visibility( "default" ) ) ) int __libc_start_main( p2sr::main_fn_t main, int count, char** arguments, void* init, void* fini, void* rtld_fini,
                                                                               void* stack_end ) {
	using start_main_fn_t      = int ( * )( p2sr::main_fn_t, int, char**, void*, void*, void*, void* );
	static const auto original = reinterpret_cast< start_main_fn_t >( dlsym( RTLD_NEXT, "__libc_start_main" ) );
	if( !original )
		std::abort( );

	if( p2sr::g_in_game && main ) {
		p2sr::g_main = main;
		main         = &p2sr::start_then_main;
	}
	return original( main, count, arguments, init, fini, rtld_fini, stack_end );
}

// lets the boot step and tools check which build the core is.
extern "C" __attribute__( ( visibility( "default" ) ) ) const char* p2sr_core_version( ) {
	return p2sr::version( );
}
