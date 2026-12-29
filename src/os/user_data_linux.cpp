#include "user_data.h"

#include "text.h"

#include <fcntl.h>
#include <unistd.h>

#include <cstdlib>
#include <ctime>
#include <filesystem>

namespace p2sr::os {
	namespace {
		namespace fs = std::filesystem;

		// the name something has in a folder, for one with other capitals. as it was when there is none.
		fs::path name_on_disk( const fs::path& folder, const fs::path& name ) {
			std::error_code error;

			if( fs::exists( folder / name, error ) )
				return name;

			for( fs::directory_iterator entry{ folder, error }, end; !error && entry != end; entry.increment( error ) ) {
				const fs::path found = entry->path( ).filename( );

				if( lowercase( found.string( ) ) == lowercase( name.string( ) ) )
					return found;
			}

			return name;
		}
	}

	std::string user_data_folder( ) {
		const char* data = std::getenv( "XDG_DATA_HOME" );
		if( data && data[ 0 ] == '/' )
			return std::string( data ) + "/p2sr-client";

		const char* home = std::getenv( "HOME" );
		if( home && home[ 0 ] == '/' )
			return std::string( home ) + "/.local/share/p2sr-client";

		return { };
	}

	std::string user_data_folder( const std::string& data_switch ) {
		return data_switch.empty( ) ? user_data_folder( ) : data_switch;
	}

	std::string game_path( const std::string& folder ) {
		return folder;
	}

	std::string path_from_game( const std::string& path ) {
		std::error_code error;

		if( fs::exists( path, error ) )
			return path;

		// the game gives a VPK's path in lowercase.
		fs::path found;

		for( const fs::path& name : fs::path{ path } )
			found /= found.empty( ) ? name : name_on_disk( found, name );

		return found.string( );
	}

	void local_time_text( char ( &out )[ 32 ] ) noexcept {
		timespec now{ };
		clock_gettime( CLOCK_REALTIME, &now );
		std::tm local{ };
		localtime_r( &now.tv_sec, &local );
		std::snprintf( out, sizeof( out ), "%02d:%02d:%02d.%03ld", local.tm_hour, local.tm_min, local.tm_sec,
		               now.tv_nsec / 1000000 );
	}

	std::int64_t local_offset_seconds( std::int64_t unix_time ) noexcept {
		const time_t time = static_cast< time_t >( unix_time );
		std::tm      local{ };

		return localtime_r( &time, &local ) ? static_cast< std::int64_t >( local.tm_gmtoff ) : 0;
	}

	bool append_file( const std::string& path, const char* data, std::size_t size ) {
		// close-on-exec, so a game the boot step starts doesn't inherit it.
		const int file = open( path.c_str( ), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644 );
		if( file < 0 )
			return false;

		const bool ok = size == 0 || write( file, data, size ) == static_cast< ssize_t >( size );
		close( file );

		return ok;
	}

	std::string environment_variable( const char* name ) {
		const char* value = std::getenv( name );
		return value ? value : "";
	}

	void set_environment_default( const char* name, const std::string& value ) {
		setenv( name, value.c_str( ), 0 );
	}

	void set_environment_variable( const char* name, const std::string& value ) {
		if( value.empty( ) )
			unsetenv( name );
		else
			setenv( name, value.c_str( ), 1 );
	}

	void add_environment_list( const char* name, const std::string& value ) {
		const std::string current = environment_variable( name );
		const std::string joined  = join_environment_list( current, value, ':' );
		if( joined != current )
			setenv( name, joined.c_str( ), 1 );
	}

	bool loader_ignores_environment( ) noexcept {
		return false;
	}
}
