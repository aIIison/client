#include "boot_log.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace p2sr::boot {
	namespace {
		int         g_log{ -1 };
		std::string g_log_path;
	}

	std::string user_data_folder( ) {
		// $XDG_DATA_HOME/p2sr-client, which defaults to ~/.local/share.
		const char* data = std::getenv( "XDG_DATA_HOME" );
		if( data && data[ 0 ] == '/' )
			return std::string( data ) + "/p2sr-client";

		const char* home = std::getenv( "HOME" );
		if( !home || home[ 0 ] != '/' )
			return { };

		return std::string( home ) + "/.local/share/p2sr-client";
	}

	void open_log( ) {
		const std::string folder = user_data_folder( );
		if( folder.empty( ) )
			return;

		// ~/.local/share itself may not exist on a fresh account.
		const std::string logs = folder + "/logs";
		for( std::size_t slash = 1; slash != std::string::npos; slash = logs.find( '/', slash + 1 ) )
			mkdir( logs.substr( 0, slash ).c_str( ), 0755 );
		mkdir( logs.c_str( ), 0755 );

		// keep the previous run for bug reports.
		const std::string current  = logs + "/p2sr.log";
		const std::string previous = logs + "/p2sr.previous.log";
		std::rename( current.c_str( ), previous.c_str( ) );

		// append-only, so the core's lines and ours never overwrite each
		// other; close-on-exec, so the game doesn't inherit the descriptor.
		g_log = open( current.c_str( ), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644 );
		if( g_log >= 0 )
			g_log_path = current;
	}

	const std::string& log_path( ) {
		return g_log_path;
	}

	void write_log( const char* format, ... ) {
		if( g_log < 0 )
			return;

		timespec now{ };
		clock_gettime( CLOCK_REALTIME, &now );
		std::tm local{ };
		localtime_r( &now.tv_sec, &local );

		char      line[ 4096 ]{ };
		const int prefix = std::snprintf( line, sizeof( line ), "%02d:%02d:%02d.%03ld ", local.tm_hour, local.tm_min, local.tm_sec, now.tv_nsec / 1000000 );

		std::va_list arguments;
		va_start( arguments, format );
		const int written = std::vsnprintf( line + prefix, sizeof( line ) - prefix - 1, format, arguments );
		va_end( arguments );

		// a line that didn't fit is cut, never dropped.
		std::size_t length = static_cast< std::size_t >( prefix ) + ( written < 0 ? 0 : static_cast< std::size_t >( written ) );
		if( length > sizeof( line ) - 2 )
			length = sizeof( line ) - 2;
		line[ length++ ] = '\n';

		const ssize_t unused = write( g_log, line, length );
		static_cast< void >( unused );
	}

	// the Linux boot step replaces itself with the game (exec), so there is
	// no process left to watch; the core logs where it loaded instead.
	void log_module_loads( ) {
	}
}
