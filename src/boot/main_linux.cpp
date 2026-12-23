#include "boot_instant.h"
#include "boot_launch.h"
#include "boot_log.h"
#include "boot_update.h"
#include "files.h"
#include "os.h"
#include "p2sr_version.h"
#include "relaunch.h"
#include "text.h"
#include "user_data.h"

#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// the Linux boot step. The desktop entry runs `<client>/p2sr` (Steam's
// %command% after it works too): we find the game's start script, put the core
// in LD_PRELOAD, add the default switches after the start script and exec the
// command unchanged otherwise. The dynamic loader then initialises
// the core inside portal2_linux before the game's own code runs (see
// docs/re/loader.md); the core takes itself back out of LD_PRELOAD there, so
// processes the game starts don't inherit it.
namespace p2sr::boot {
	namespace {
		constexpr const char* core_name = "p2sr_core.so";

		bool file_exists( const std::string& path ) {
			return access( path.c_str( ), F_OK ) == 0;
		}

		// Portal 2's folder from Steam's libraries, for running p2sr without
		// %command%; empty when it isn't installed.
		std::string find_game_in_steam( ) {
			const char* home = std::getenv( "HOME" );
			if( !home || !home[ 0 ] )
				return { };

			const std::string roots[]{ std::string( home ) + "/.local/share/Steam",
			                           std::string( home ) + "/.steam/steam", std::string( home ) + "/.steam/root" };

			for( const std::string& root : roots ) {
				// a missing file reads as empty: no libraries, no install folder.
				std::string folders;
				read_file( root + "/steamapps/libraryfolders.vdf", folders );
				std::vector< std::string > libraries = steam_library_folders( folders );
				libraries.insert( libraries.begin( ), root );

				for( const std::string& library : libraries ) {
					std::string manifest;
					read_file( library + "/steamapps/appmanifest_" + game_app_id + ".acf", manifest );

					const std::string install_dir = steam_install_dir( manifest );
					if( install_dir.empty( ) )
						continue;

					const std::string folder = library + "/steamapps/common/" + install_dir;
					if( file_exists( folder + "/portal2.sh" ) )
						return folder;
				}
			}

			return { };
		}

		// LD_PRELOAD with the core in front; the variable accepts ':' or
		// blanks between entries, and the core is added only once.
		std::string preload_with( const std::string& core_path ) {
			const char* current = std::getenv( "LD_PRELOAD" );
			if( !current || !current[ 0 ] )
				return core_path;

			if( std::strstr( current, core_path.c_str( ) ) )
				return current;

			return core_path + ":" + current;
		}

		int fail( const std::string& message ) {
			std::fprintf( stderr, "p2sr: %s\n", message.c_str( ) );
			write_log( "[p2sr] error: %s", message.c_str( ) );

			if( !log_path( ).empty( ) )
				std::fprintf( stderr, "p2sr: details in %s\n", log_path( ).c_str( ) );

			return 1;
		}

		// a command as one line, for the log.
		std::string joined( const std::vector< std::string >& command ) {
			std::string line;

			for( const std::string& argument : command )
				line += ( line.empty( ) ? "" : " " ) + argument;

			return line;
		}

		int boot( int argc, char** argv ) {
			// a test run's -p2sr_data, which the game gets too, else the player's folder.
			const launch_options_t options = parse_launch_options( std::vector< std::string >( argv, argv + argc ) );
			const std::string      data_folder = os::user_data_folder( options.m_data );
			open_log( data_folder );
			write_log( "[p2sr] p2sr %s starting", P2SR_VERSION );

			const std::string self = os::executable_path( );
			if( self.empty( ) )
				return fail( "couldn't find its own path (/proc/self/exe)." );

			std::vector< std::string > command( argv + 1, argv + argc );
			write_log( "[p2sr] command: %s", joined( command ).c_str( ) );

			// a restart from the game: the game it replaces still
			// holds the core, the game's files and Steam's launch until it has
			// exited.
			std::string waited;

			if( !os::wait_for_previous_game( 120000, waited ) )
				return fail( "P2SR Client couldn't restart the game: " + waited +
				             ". Close Portal 2, then start P2SR Client again." );

			// the core's restart starts this again with the same arguments,
			// kept apart by a character no argument holds (relaunch_linux.cpp).
			std::string own_arguments;

			for( std::size_t index = 0; index < command.size( ); ++index )
				own_arguments += ( index ? "\x1f" : "" ) + command[ index ];

			os::remember_boot( self, own_arguments );

			const std::string client_folder = folder_of( self );
			const std::string core_path     = client_folder + "/" + core_name;

			// a staged update goes in before anything else; the new
			// p2sr then starts over with the same arguments, so the new boot
			// step runs with the new core.
			std::string update_version, update_problem;

			const apply_t update = apply_update( client_folder, P2SR_VERSION, "p2sr", core_name, update_version,
			                                     update_problem );
			if( update == apply_t::applied ) {
				write_log( "[p2sr] update %s installed; starting it", update_version.c_str( ) );
				const std::string updated = client_folder + "/p2sr";
				execv( updated.c_str( ), argv );

				return fail( "the update to " + update_version + " was installed, but its p2sr couldn't start: " +
				             std::strerror( errno ) + ". Start P2SR Client again." );
			}

			if( update == apply_t::failed )
				write_log( "[p2sr] update %s couldn't be installed, the old files are back: %s",
				           update_version.c_str( ), update_problem.c_str( ) );

			if( !file_exists( core_path ) )
				return fail( std::string( core_name ) + " is missing from " + client_folder +
				             ". Reinstall P2SR Client; p2sr and " + core_name + " belong in the same folder." );

			// without %command% (the desktop entry, or a non-Steam game in
			// Steam), the start script from Steam's libraries goes in front of
			// the switches.
			std::size_t game_index = linux_game_index( command );
			if( game_index == command.size( ) ) {
				const std::string game = find_game_in_steam( );
				if( game.empty( ) )
					return fail( "Portal 2 wasn't found. Install Portal 2 in Steam, then start P2SR Client again." );

				command.insert( command.begin( ), game + "/portal2.sh" );
				game_index = 0;
				write_log( "[p2sr] game from Steam's libraries: %s", game.c_str( ) );

				// as on Windows: steam_api needs the app id when Steam didn't start the game.
				os::set_environment_default( "SteamAppId", game_app_id );
				os::set_environment_default( "SteamGameId", game_app_id );
			}

			add_default_switches( command, game_index );

			// after a game with instant savestates: os::ask_two has
			// no Linux dialog yet, so it starts without them and the log says why.
			choose_instant_savestates( data_folder, !options.m_test_script.empty( ) );

			const std::string preload = preload_with( core_path );
			if( setenv( "LD_PRELOAD", preload.c_str( ), 1 ) != 0 )
				return fail( std::string( "couldn't set LD_PRELOAD: " ) + std::strerror( errno ) );

			write_log( "[p2sr] LD_PRELOAD=%s", preload.c_str( ) );
			write_log( "[p2sr] starting: %s", joined( command ).c_str( ) );

			std::vector< char* > arguments;

			for( std::string& argument : command )
				arguments.push_back( argument.data( ) );

			arguments.push_back( nullptr );

			execvp( arguments[ 0 ], arguments.data( ) );

			// only reached when exec failed.
			return fail( "couldn't start " + command[ 0 ] + ": " + std::strerror( errno ) );
		}
	}
}

int main( int argc, char** argv ) {
	return p2sr::boot::boot( argc, argv );
}
