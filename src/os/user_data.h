#pragma once

#include <algorithm>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

// the user data folder, the log in it and the environment, for the boot step and the
// core's start-up, before the engine console exists.
namespace p2sr::os {
	// %APPDATA%/P2SR Client on Windows; $XDG_DATA_HOME/p2sr-client, else
	// ~/.local/share/p2sr-client, on Linux. UTF-8 with '/' separators; empty
	// when the environment doesn't say.
	std::string user_data_folder( );

	// the folder a run uses: the value of -p2sr_data <path> when it was given, with
	// '/' separators, else the default above. a test run passes its own, and nothing
	// of it, logs included, may reach the player's.
	std::string user_data_folder( const std::string& data_switch );

	// a folder's path as the game's file functions take it. on Windows they read it in the computer's own code page, so
	// one with other letters gives its short name; empty when it has none. the folder has to exist.
	std::string game_path( const std::string& folder );

	// a path the game's file functions gave, as the client writes one: UTF-8 with '/', and where the file is there, long
	// names for short ones and the capitals it has on disk.
	std::string path_from_game( const std::string& path );

	// the local time as "hh:mm:ss.mmm", for log lines.
	void local_time_text( char ( &out )[ 32 ] ) noexcept;

	// how far the player's local time is ahead of UTC at a unix time, in
	// seconds (daylight saving included); 0 when the OS can't say.
	std::int64_t local_offset_seconds( std::int64_t unix_time ) noexcept;

	// appends to the file at a UTF-8 path, creating it. append-only and
	// shared, so the boot step's and the core's lines in the same log never
	// overwrite each other. false when it can't be opened. a log written while the game runs is a LogFile.
	bool append_file( const std::string& path, const char* data, std::size_t size );

	// an environment variable of this process as the OS has it (on Windows
	// the C runtime's getenv misses later changes); empty when unset.
	std::string environment_variable( const char* name );

	// sets an environment variable of this process, unless whoever started
	// it already set one, so a user's own setting wins. for the boot step and
	// the core's start-up, before any game module reads it.
	void set_environment_default( const char* name, const std::string& value );

	// sets an environment variable of this process whatever it held, or
	// takes it away for an empty value: the boot step's word to the core.
	void set_environment_variable( const char* name, const std::string& value );

	// adds value to a list variable of this process (paths or names, split
	// by ';' on Windows and ':' on Linux, as the Vulkan loader reads them),
	// after what whoever started the game put there; nothing if it is in it.
	void add_environment_list( const char* name, const std::string& value );

	// whether the Vulkan loader ignores such variables in this process: on Windows one
	// above medium integrity (run as administrator), like the loader's own check;
	// never on Linux, where it only ignores them in a setuid process.
	bool loader_ignores_environment( ) noexcept;

	// list with value added at its end, split by separator; list itself when
	// value is already one of its items.
	inline std::string join_environment_list( const std::string& list, const std::string& value, char separator ) {
		for( std::size_t start = 0; start <= list.size( ); ) {
			const std::size_t end = std::min< std::size_t >( list.find( separator, start ), list.size( ) );
			if( list.compare( start, end - start, value ) == 0 )
				return list;

			start = end + 1;
		}

		return list.empty( ) ? value : list + separator + value;
	}

	// one log line: the local time, the printf-style text and a newline. one too long
	// for size is cut, never dropped. returns its length without the terminator.
	inline std::size_t format_log_line( char* line, std::size_t size, const char* format,
	                                    std::va_list arguments ) noexcept {
		if( !line || size < 32 )
			return 0;

		// a time is far shorter than the 32 characters there are at least.
		char time[ 32 ]{ };
		local_time_text( time );
		std::size_t length = static_cast< std::size_t >( std::snprintf( line, size, "%s ", time ) );

		// the last two characters are the newline's and the terminator's.
		const int written = std::vsnprintf( line + length, size - length - 1, format, arguments );
		if( written > 0 )
			length = std::min< std::size_t >( length + static_cast< std::size_t >( written ), size - 2 );

		line[ length++ ] = '\n';
		line[ length ]   = '\0';

		return length;
	}
}
