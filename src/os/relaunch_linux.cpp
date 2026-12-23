#include "relaunch.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <thread>
#include <vector>

extern char** environ;

// the restart on Linux. The boot step execs the game, so the game's
// process is the one p2sr started as, with its environment: the boot step
// keeps its path and arguments there, and the game starts p2sr again as a
// child in a session of its own. Under Steam's scout runtime the game runs
// on the host (LD_LIBRARY_PATH, no container), so that p2sr outlives it, and
// Steam's reaper adopts it and counts the new game as the same launch.
namespace p2sr::os {
	namespace {
		// process environment only: nothing is written.
		constexpr const char* boot_path_variable      = "P2SR_BOOT_PATH";
		constexpr const char* boot_arguments_variable = "P2SR_BOOT_ARGUMENTS";
		constexpr const char* wait_variable           = "P2SR_WAIT_FOR_GAME";

		// between the arguments in boot_arguments_variable: an argument can
		// hold blanks and quotes, never this.
		constexpr char argument_separator = '\x1f';

		std::string variable( const char* name ) {
			const char* value = std::getenv( name );
			return value ? value : "";
		}

		std::vector< std::string > split_arguments( const std::string& joined ) {
			std::vector< std::string > arguments;
			std::size_t                start = 0;
			while( start <= joined.size( ) && !joined.empty( ) ) {
				const std::size_t end = joined.find( argument_separator, start );
				arguments.push_back(
				    joined.substr( start, end == std::string::npos ? std::string::npos : end - start ) );

				if( end == std::string::npos )
					break;

				start = end + 1;
			}

			return arguments;
		}

		// gone, or a zombie its parent hasn't collected yet: it holds
		// nothing any more.
		bool has_exited( pid_t id ) {
			if( kill( id, 0 ) != 0 && errno == ESRCH )
				return true;

			// "<pid> (<name>) <state> ...": the state follows the last ')'.
			std::ifstream stat( "/proc/" + std::to_string( id ) + "/stat" );
			std::string   line;

			if( !std::getline( stat, line ) )
				return true;

			const std::size_t name_end = line.rfind( ')' );
			return name_end != std::string::npos && name_end + 2 < line.size( ) && line[ name_end + 2 ] == 'Z';
		}
	}

	void remember_boot( const std::string& path, const std::string& command_line ) {
		setenv( boot_path_variable, path.c_str( ), 1 );
		setenv( boot_arguments_variable, command_line.c_str( ), 1 );
	}

	bool can_relaunch( ) {
		const std::string path = variable( boot_path_variable );
		return !path.empty( ) && std::getenv( boot_arguments_variable ) && access( path.c_str( ), X_OK ) == 0;
	}

	bool relaunch_after_exit( std::uint32_t& id, std::string& problem ) {
		const std::string path = variable( boot_path_variable );
		if( path.empty( ) || !std::getenv( boot_arguments_variable ) ) {
			problem = "the game wasn't started through p2sr";
			return false;
		}

		// everything the child needs is made before the fork: after it, the
		// child only calls what is safe in a copy of a threaded process.
		std::vector< std::string > arguments = split_arguments( variable( boot_arguments_variable ) );
		arguments.insert( arguments.begin( ), path );
		std::vector< char* > argv;

		for( std::string& argument : arguments )
			argv.push_back( argument.data( ) );

		argv.push_back( nullptr );

		// this environment, with the variable naming this process.
		const std::string    wait = std::string( wait_variable ) + "=" + std::to_string( getpid( ) );
		const std::size_t    name = std::strlen( wait_variable );
		std::vector< char* > envp;

		for( char** entry = environ; entry && *entry; ++entry ) {
			if( std::strncmp( *entry, wait_variable, name ) != 0 || ( *entry )[ name ] != '=' )
				envp.push_back( *entry );
		}

		envp.push_back( const_cast< char* >( wait.c_str( ) ) );
		envp.push_back( nullptr );

		// the exec's error comes back through a pipe that closes when the
		// exec succeeds.
		int report[ 2 ];

		if( pipe2( report, O_CLOEXEC ) != 0 ) {
			problem = std::string( "p2sr couldn't start: " ) + std::strerror( errno );
			return false;
		}

		const pid_t child = fork( );
		if( child == 0 ) {
			// a session of its own: the game's process group can end without it.
			setsid( );
			execve( argv[ 0 ], argv.data( ), envp.data( ) );
			const int                      error   = errno;
			[[maybe_unused]] const ssize_t written = write( report[ 1 ], &error, sizeof( error ) );
			_exit( 127 );
		}

		close( report[ 1 ] );

		if( child < 0 ) {
			problem = std::string( "p2sr couldn't start: " ) + std::strerror( errno );
			close( report[ 0 ] );

			return false;
		}

		int     error = 0;
		ssize_t read_bytes;

		do
			read_bytes = read( report[ 0 ], &error, sizeof( error ) );
		while( read_bytes < 0 && errno == EINTR );
		close( report[ 0 ] );

		if( read_bytes == static_cast< ssize_t >( sizeof( error ) ) ) {
			problem = path + " couldn't start: " + std::strerror( error );
			return false;
		}

		id = static_cast< std::uint32_t >( child );
		return true;
	}

	bool wait_for_previous_game( std::uint32_t timeout_ms, std::string& problem ) {
		const std::string named = variable( wait_variable );
		if( named.empty( ) )
			return true;

		// once: the game this process starts doesn't inherit it.
		unsetenv( wait_variable );
		const long id = std::strtol( named.c_str( ), nullptr, 10 );
		if( id <= 0 )
			return true;

		const auto deadline = std::chrono::steady_clock::now( ) + std::chrono::milliseconds{ timeout_ms };
		while( !has_exited( static_cast< pid_t >( id ) ) ) {
			if( std::chrono::steady_clock::now( ) >= deadline ) {
				problem = "the game before the restart didn't close within " + std::to_string( timeout_ms / 1000 ) +
				          " seconds";

				return false;
			}

			std::this_thread::sleep_for( std::chrono::milliseconds{ 100 } );
		}

		return true;
	}
}
