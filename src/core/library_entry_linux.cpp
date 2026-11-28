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

		// runs when the dynamic loader initialises the core: before
		// portal2_linux's own initialisers and main when preloaded.
		__attribute__( ( constructor ) ) void load( ) {
			if( !in_game( ) )
				return;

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

// lets the boot step and tools check which build the core is.
extern "C" __attribute__( ( visibility( "default" ) ) ) const char* p2sr_core_version( ) {
	return p2sr::version( );
}
