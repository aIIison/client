#include "file_picker.h"

#include "desktop_linux.h"

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace p2sr::os {
	namespace {
		// how one picker program ended.
		enum class run_t {
			picked,
			cancelled,
			missing,  // not installed, or it couldn't start
		};

		// runs a picker program with its output read through a pipe and
		// waits for it, on the picker's thread. zenity and kdialog print the
		// chosen path and exit with 0, and exit with 1 when cancelled.
		run_t run_picker( std::vector< std::string > arguments, std::string& path ) {
			std::vector< std::string > environment = desktop_environment( );
			std::vector< char* >       envp;
			for( std::string& entry : environment )
				envp.push_back( entry.data( ) );
			envp.push_back( nullptr );

			std::vector< char* > argv;
			for( std::string& argument : arguments )
				argv.push_back( argument.data( ) );
			argv.push_back( nullptr );

			int output[ 2 ]{ };
			if( pipe2( output, O_CLOEXEC ) != 0 )
				return run_t::missing;

			// the child's stdout is the pipe; its stderr (GTK and Qt warnings) goes nowhere.
			posix_spawn_file_actions_t actions;
			posix_spawn_file_actions_init( &actions );
			posix_spawn_file_actions_adddup2( &actions, output[ 1 ], STDOUT_FILENO );
			posix_spawn_file_actions_addopen( &actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0 );

			pid_t     child{ };
			const int spawned = posix_spawnp( &child, argv[ 0 ], &actions, nullptr, argv.data( ), envp.data( ) );
			posix_spawn_file_actions_destroy( &actions );
			close( output[ 1 ] );
			if( spawned != 0 ) {
				close( output[ 0 ] );
				return run_t::missing;
			}

			std::string text;
			char        buffer[ 512 ];
			for( ;; ) {
				const ssize_t got = read( output[ 0 ], buffer, sizeof( buffer ) );
				if( got > 0 )
					text.append( buffer, static_cast< std::size_t >( got ) );
				else if( got == 0 || errno != EINTR )
					break;
			}
			close( output[ 0 ] );

			int status{ };
			while( waitpid( child, &status, 0 ) < 0 && errno == EINTR ) {
			}
			if( !WIFEXITED( status ) || WEXITSTATUS( status ) == 127 )
				return run_t::missing;
			if( WEXITSTATUS( status ) != 0 )
				return run_t::cancelled;

			while( !text.empty( ) && ( text.back( ) == '\n' || text.back( ) == '\r' ) )
				text.pop_back( );
			if( text.empty( ) )
				return run_t::cancelled;

			path = std::move( text );
			return run_t::picked;
		}

		void run_dialog( file_pick_t& pick, const std::string& title, const std::string& label, const std::string& extension ) {
			const std::string pattern = "*." + extension;
			const char*       home    = std::getenv( "HOME" );
			const std::string start   = home && home[ 0 ] ? std::string{ home } + "/" : std::string{ "." };

			// zenity first (GNOME and most desktops), then kdialog (KDE).
			run_t ran = run_picker( { "zenity", "--file-selection", "--title=" + title, "--filename=" + start, "--file-filter=" + label + " (" + pattern + ") | " + pattern }, pick.m_path );
			if( ran == run_t::missing )
				ran = run_picker( { "kdialog", "--title", title, "--getopenfilename", start, pattern + "|" + label }, pick.m_path );

			if( ran == run_t::missing ) {
				pick.m_path.clear( );
				pick.m_problem = "no file picker was found: install zenity or kdialog";
			}
			pick.m_status.store( ran == run_t::picked ? pick_status_t::picked : ran == run_t::cancelled ? pick_status_t::cancelled
			                                                                                            : pick_status_t::unavailable,
			                     std::memory_order_release );
		}
	}

	std::shared_ptr< const file_pick_t > pick_file( const char* title, const char* filter_label, const char* extension ) {
		auto pick = std::make_shared< file_pick_t >( );
		try {
			std::thread{ [ pick, title = std::string{ title ? title : "" }, label = std::string{ filter_label ? filter_label : "" }, extension = std::string{ extension ? extension : "" } ] {
				run_dialog( *pick, title, label, extension );
			} }.detach( );
		} catch( ... ) {
			pick->m_problem = "the file picker's thread couldn't be started";
			pick->m_status.store( pick_status_t::unavailable, std::memory_order_release );
		}

		return pick;
	}
}
