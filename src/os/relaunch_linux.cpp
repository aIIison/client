#include "relaunch.h"

#include <fcntl.h>
#include <linux/close_range.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/syscall.h>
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

// the restart on Linux. the boot step becomes the game's start script, so the game has p2sr's environment; it starts
// p2sr again as a child in a session of its own. that p2sr outlives the game, and Steam's reaper adopts it as the same
// launch. it runs where the game ran: in Steam's container, if there is one (docs/re/loader.md).
namespace p2sr::os {
	namespace {
		// process environment only: nothing is written.
		constexpr const char* boot_path_variable      = "P2SR_BOOT_PATH";
		constexpr const char* boot_arguments_variable = "P2SR_BOOT_ARGUMENTS";
		constexpr const char* boot_mounts_variable    = "P2SR_BOOT_MOUNTS";
		constexpr const char* wait_variable           = "P2SR_WAIT_FOR_GAME";

		// between the arguments in boot_arguments_variable: an argument can
		// hold blanks and quotes, never this.
		constexpr char argument_separator = '\x1f';

		std::string variable( const char* name ) {
			const char* value = std::getenv( name );
			return value ? value : "";
		}

		// the name of the file system view (mount namespace) this process has, such as "mnt:[4026531841]". every
		// container has one of its own. empty when the kernel doesn't say.
		std::string mount_namespace( ) {
			char          name[ 64 ];
			const ssize_t length = readlink( "/proc/self/ns/mnt", name, sizeof( name ) );
			return length > 0 ? std::string( name, static_cast< std::size_t >( length ) ) : std::string{ };
		}

		std::vector< std::string > split_arguments( const std::string& joined ) {
			std::vector< std::string > arguments;

			if( joined.empty( ) )
				return arguments;

			std::size_t start = 0;
			std::size_t end   = joined.find( argument_separator );
			while( end != std::string::npos ) {
				arguments.push_back( joined.substr( start, end - start ) );
				start = end + 1;
				end   = joined.find( argument_separator, start );
			}

			arguments.push_back( joined.substr( start ) );
			return arguments;
		}

		// gone, or a zombie its parent hasn't collected yet: it holds
		// nothing any more.
		bool exited( pid_t id ) {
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

		// this environment, with the variable naming this process in place of any
		// other. wait is what the list's entry points at.
		std::vector< char* > child_environment( std::string& wait ) {
			wait = std::string{ wait_variable } + "=" + std::to_string( getpid( ) );

			const std::size_t    name = std::strlen( wait_variable );
			std::vector< char* > entries;

			for( char** entry = environ; entry && *entry; ++entry ) {
				if( std::strncmp( *entry, wait_variable, name ) != 0 || ( *entry )[ name ] != '=' )
					entries.push_back( *entry );
			}

			entries.push_back( wait.data( ) );
			entries.push_back( nullptr );

			return entries;
		}

		// what the game has open closes with the exec, except 0 to 2, where it prints to. otherwise the new game would
		// have the old one's files and ports, too, and hand them on with its own in the next restart.
		void close_files_on_exec( ) noexcept {
			constexpr unsigned int first{ 3 };
			if( syscall( SYS_close_range, first, ~0u, CLOSE_RANGE_CLOEXEC ) == 0 )
				return;

			// a kernel before 5.11: one by one.
			rlimit limit{ };
			getrlimit( RLIMIT_NOFILE, &limit );

			for( rlim_t file = first; file < limit.rlim_cur; ++file )
				fcntl( static_cast< int >( file ), F_SETFD, FD_CLOEXEC );
		}

		// the child of the fork: becomes p2sr, or reports why not. only calls what is
		// safe in a copy of a threaded process.
		[[noreturn]] void become_boot( char* const* argv, char* const* envp, int report ) noexcept {
			// a session of its own: the game's process group can end without it.
			setsid( );
			close_files_on_exec( );
			execve( argv[ 0 ], argv, envp );

			const int                      error   = errno;
			[[maybe_unused]] const ssize_t written = write( report, &error, sizeof( error ) );
			_exit( 127 );
		}

		// what the child reported: 0 when the exec closed the pipe.
		int read_report( int report ) noexcept {
			int     error = 0;
			ssize_t got;

			do
				got = read( report, &error, sizeof( error ) );
			while( got < 0 && errno == EINTR );

			return got == static_cast< ssize_t >( sizeof( error ) ) ? error : 0;
		}
	}

	void remember_boot( const std::string& path, const std::string& command_line ) {
		setenv( boot_path_variable, path.c_str( ), 1 );
		setenv( boot_arguments_variable, command_line.c_str( ), 1 );

		// the first start's, which every restart keeps.
		setenv( boot_mounts_variable, mount_namespace( ).c_str( ), 0 );
	}

	bool restarted_in_container( ) {
		const std::string first = variable( boot_mounts_variable );
		const std::string own   = mount_namespace( );
		return !first.empty( ) && !own.empty( ) && own != first;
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

		// everything the child needs is made before the fork.
		std::vector< std::string > arguments = split_arguments( variable( boot_arguments_variable ) );
		arguments.insert( arguments.begin( ), path );

		std::vector< char* > argv;

		for( std::string& argument : arguments )
			argv.push_back( argument.data( ) );

		argv.push_back( nullptr );

		std::string                wait;
		const std::vector< char* > envp = child_environment( wait );

		// the exec's error comes back through a pipe that closes when the
		// exec succeeds.
		int report[ 2 ];

		if( pipe2( report, O_CLOEXEC ) != 0 ) {
			problem = std::string( "p2sr couldn't start: " ) + std::strerror( errno );
			return false;
		}

		const pid_t child = fork( );
		if( child == 0 )
			become_boot( argv.data( ), envp.data( ), report[ 1 ] );

		const int fork_error = errno;
		close( report[ 1 ] );

		if( child < 0 ) {
			problem = std::string( "p2sr couldn't start: " ) + std::strerror( fork_error );
			close( report[ 0 ] );

			return false;
		}

		const int error = read_report( report[ 0 ] );
		close( report[ 0 ] );

		if( error != 0 ) {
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

		// asked again and again: it isn't this process's child.
		const auto deadline = std::chrono::steady_clock::now( ) + std::chrono::milliseconds{ timeout_ms };
		while( !exited( static_cast< pid_t >( id ) ) ) {
			if( std::chrono::steady_clock::now( ) >= deadline ) {
				problem = "the game before the restart didn't close within " + std::to_string( timeout_ms / 1000 ) +
				          " seconds";

				return false;
			}

			std::this_thread::sleep_for( std::chrono::milliseconds{ 10 } );
		}

		return true;
	}
}
