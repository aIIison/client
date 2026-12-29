#include "desktop_linux.h"

#include "user_data.h"

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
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

		// PATH from before the Steam Runtime put its folders in front.
		std::string system_path( ) {
			const std::string saved = environment_variable( "SYSTEM_PATH" );
			return saved.empty( ) ? environment_variable( "PATH" ) : saved;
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
		const std::string          libraries = environment_variable( "SYSTEM_LD_LIBRARY_PATH" );
		std::vector< std::string > out{ "PATH=" + system_path( ) };

		if( !libraries.empty( ) )
			out.push_back( "LD_LIBRARY_PATH=" + libraries );

		for( char** entry = environ; entry && *entry; ++entry ) {
			const bool replaced = std::strncmp( *entry, "PATH=", 5 ) == 0 || std::strncmp( *entry, "LD_PRELOAD=", 11 ) == 0 ||
			                      std::strncmp( *entry, "LD_LIBRARY_PATH=", 16 ) == 0;
			if( !replaced )
				out.emplace_back( *entry );
		}

		return out;
	}

	std::string find_desktop_program( const std::string& name ) {
		const std::string folders = system_path( );
		std::size_t       from    = 0;

		while( from < folders.size( ) ) {
			const std::size_t end     = std::min( folders.find( ':', from ), folders.size( ) );
			std::string       program = folders.substr( from, end - from ) + "/" + name;
			if( access( program.c_str( ), X_OK ) == 0 )
				return program;

			from = end + 1;
		}

		return { };
	}

	program_result_t run_desktop_program( std::vector< std::string > arguments ) {
		std::vector< std::string > environment = desktop_environment( );
		std::vector< char* >       envp        = pointers( environment );
		std::vector< char* >       argv        = pointers( arguments );
		program_result_t           result;

		const std::string program = find_desktop_program( arguments[ 0 ] );
		if( program.empty( ) )
			return result;

		int output[ 2 ]{ };

		if( pipe2( output, O_CLOEXEC ) != 0 )
			return result;

		// the child's stdout is the pipe; its stderr (GTK and Qt warnings) goes nowhere.
		posix_spawn_file_actions_t actions;
		posix_spawn_file_actions_init( &actions );
		posix_spawn_file_actions_adddup2( &actions, output[ 1 ], STDOUT_FILENO );
		posix_spawn_file_actions_addopen( &actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0 );

		pid_t     child{ };
		const int spawned = posix_spawn( &child, program.c_str( ), &actions, nullptr, argv.data( ), envp.data( ) );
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
