#include "desktop_linux.h"

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>

extern char** environ;

namespace p2sr::os {
	namespace {
		// a null-terminated list of the texts' pointers, as posix_spawn takes it.
		std::vector< char* > pointers( std::vector< std::string >& texts ) {
			std::vector< char* > list;

			for( std::string& text : texts )
				list.push_back( text.data( ) );

			list.push_back( nullptr );
			return list;
		}

		// everything until the other end closes.
		std::string read_all( int file ) {
			std::string text;
			char        buffer[ 512 ];

			for( ;; ) {
				const ssize_t got = read( file, buffer, sizeof( buffer ) );
				if( got > 0 )
					text.append( buffer, static_cast< std::size_t >( got ) );
				else if( got == 0 || errno != EINTR )
					return text;
			}
		}
	}

	std::vector< std::string > desktop_environment( ) {
		const char*                system_path = std::getenv( "SYSTEM_LD_LIBRARY_PATH" );
		std::vector< std::string > out;

		for( char** entry = environ; entry && *entry; ++entry ) {
			if( std::strncmp( *entry, "LD_PRELOAD=", 11 ) == 0 || std::strncmp( *entry, "LD_LIBRARY_PATH=", 16 ) == 0 )
				continue;

			out.emplace_back( *entry );
		}

		if( system_path && system_path[ 0 ] )
			out.emplace_back( std::string{ "LD_LIBRARY_PATH=" } + system_path );

		return out;
	}

	program_result_t run_desktop_program( std::vector< std::string > arguments ) {
		std::vector< std::string > environment = desktop_environment( );
		std::vector< char* >       envp        = pointers( environment );
		std::vector< char* >       argv        = pointers( arguments );
		program_result_t           result;

		int output[ 2 ]{ };

		if( pipe2( output, O_CLOEXEC ) != 0 )
			return result;

		// the child's stdout is the pipe; its stderr (GTK and Qt warnings) goes nowhere.
		posix_spawn_file_actions_t actions;
		posix_spawn_file_actions_init( &actions );
		posix_spawn_file_actions_adddup2( &actions, output[ 1 ], STDOUT_FILENO );
		posix_spawn_file_actions_addopen( &actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0 );

		pid_t     child{ };
		const int spawned = posix_spawnp( &child, argv[ 0 ], &actions, nullptr, argv.data( ), envp.data( ) );
		posix_spawn_file_actions_destroy( &actions );

		// only the child writes, so its end closes the pipe.
		close( output[ 1 ] );

		if( spawned != 0 ) {
			close( output[ 0 ] );
			return result;
		}

		result.m_output = read_all( output[ 0 ] );
		close( output[ 0 ] );

		int status{ };
		while( waitpid( child, &status, 0 ) < 0 && errno == EINTR ) {
		}

		// 127: the child couldn't become the program.
		result.m_ran  = WIFEXITED( status ) && WEXITSTATUS( status ) != 127;
		result.m_code = result.m_ran ? WEXITSTATUS( status ) : 0;

		return result;
	}
}
