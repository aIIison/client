#include "bridge_logic.h"
#include "client.h"
#include "ui_backend.h"
#include "version.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>

namespace p2sr {
	namespace {
		// the engine console doesn't exist yet when the core loads, so the
		// first lines go to the boot log, <user data>/logs/p2sr.log, which
		// p2sr opened. the core's own logging replaces this once the engine
		// bridge (#8) is in.
		void early_log( const char* text ) {
			std::string path;
			const char* data = std::getenv( "XDG_DATA_HOME" );
			const char* home = std::getenv( "HOME" );
			if( data && data[ 0 ] == '/' )
				path = std::string( data ) + "/p2sr-client/logs/p2sr.log";
			else if( home && home[ 0 ] == '/' )
				path = std::string( home ) + "/.local/share/p2sr-client/logs/p2sr.log";
			else
				return;

			timespec now{ };
			clock_gettime( CLOCK_REALTIME, &now );
			std::tm local{ };
			localtime_r( &now.tv_sec, &local );
			char      line[ 256 ]{ };
			const int length = std::snprintf( line, sizeof( line ), "%02d:%02d:%02d.%03ld %s\n", local.tm_hour, local.tm_min, local.tm_sec, now.tv_nsec / 1000000, text );

			// append-only, like p2sr's own descriptor on the file.
			const int file = open( path.c_str( ), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644 );
			if( file < 0 )
				return;
			if( length > 0 ) {
				const ssize_t unused = write( file, line, std::strlen( line ) );
				static_cast< void >( unused );
			}
			close( file );
		}

		// $XDG_DATA_HOME/p2sr-client, else ~/.local/share/p2sr-client: the
		// folder the boot log is in. empty when neither is set.
		std::string user_data_folder( ) {
			const char* data = std::getenv( "XDG_DATA_HOME" );
			const char* home = std::getenv( "HOME" );
			if( data && data[ 0 ] == '/' )
				return std::string( data ) + "/p2sr-client";
			if( home && home[ 0 ] == '/' )
				return std::string( home ) + "/.local/share/p2sr-client";
			return { };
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
			const launch_options_t options   = parse_launch_options( count, arguments );
			const std::string      user_data = options.m_data && options.m_data[ 0 ] ? std::string( options.m_data ) : user_data_folder( );
			const bool             started   = g_client.startup( { user_data.c_str( ), options.m_safe } );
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
			char          buffer[ PATH_MAX ]{ };
			const ssize_t length = readlink( "/proc/self/exe", buffer, sizeof( buffer ) - 1 );
			if( length <= 0 )
				return false;

			const char* slash = std::strrchr( buffer, '/' );

			return std::strcmp( slash ? slash + 1 : buffer, "portal2_linux" ) == 0;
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

				const std::size_t slash = entry.rfind( '/' );
				const std::string name  = slash == std::string::npos ? entry : entry.substr( slash + 1 );
				if( !entry.empty( ) && name != "p2sr_core.so" )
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
			void* engine = dlopen( "engine.so", RTLD_NOW | RTLD_NOLOAD );
			early_log( engine ? "[p2sr] loaded after engine" : "[p2sr] loaded before engine" );
			if( engine )
				dlclose( engine );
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
