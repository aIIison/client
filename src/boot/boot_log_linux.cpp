#include "boot_log.h"

#include "user_data.h"

#include <sys/stat.h>

#include <cstdarg>
#include <cstdio>

namespace p2sr::boot {
	namespace {
		std::string g_log_path;
	}

	void open_log( ) {
		const std::string folder = os::user_data_folder( );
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

		if( os::append_file( current, nullptr, 0 ) )
			g_log_path = current;
	}

	const std::string& log_path( ) {
		return g_log_path;
	}

	void write_log( const char* format, ... ) {
		if( g_log_path.empty( ) )
			return;

		char         line[ 4096 ]{ };
		std::va_list arguments;
		va_start( arguments, format );
		const std::size_t length = os::format_log_line( line, sizeof( line ), format, arguments );
		va_end( arguments );

		os::append_file( g_log_path, line, length );
	}

	// the Linux boot step replaces itself with the game (exec), so there is
	// no process left to watch; the core logs where it loaded instead.
	void log_module_loads( ) {
	}
}
