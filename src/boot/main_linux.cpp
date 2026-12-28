#include "boot_instant.h"
#include "boot_launch.h"
#include "boot_log.h"
#include "boot_update.h"
#include "config_file.h"
#include "files.h"
#include "loading/startup_film.h"
#include "os.h"
#include "p2sr_version.h"
#include "relaunch.h"
#include "restart_cover.h"
#include "restart_cover_linux.h"
#include "splash.h"
#include "steam_folders_linux.h"
#include "text.h"
#include "user_data.h"

#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// the Linux boot step, which the desktop entry (or Steam's %command% after it) runs: it puts the core in
// LD_PRELOAD, adds the default switches after the game's start script and becomes that command. the dynamic
// loader then starts the core inside portal2_linux before the game's own code runs (docs/re/loader.md).
namespace p2sr::boot {
	namespace {
		constexpr const char* core_name = "p2sr_core.so";

		bool file_exists( const std::string& path ) {
			return access( path.c_str( ), F_OK ) == 0;
		}

		// Portal 2's folder in one of Steam's libraries; empty when it isn't there.
		std::string game_in_library( const std::string& library ) {
			std::string manifest;
			read_file( library + "/steamapps/appmanifest_" + game_app_id + ".acf", manifest );

			const std::string install_dir = steam_install_dir( manifest );
			if( install_dir.empty( ) )
				return { };

			const std::string folder = library + "/steamapps/common/" + install_dir;
			return file_exists( folder + "/portal2.sh" ) ? folder : std::string{ };
		}

		// the same in all of them, for running p2sr without %command%.
		std::string find_game_in_steam( ) {
			const char* home = std::getenv( "HOME" );
			if( !home || !home[ 0 ] )
				return { };

			for( const char* folder : os::steam_folders ) {
				// a missing file reads as empty: no libraries but Steam's own folder.
				const std::string root = std::string{ home } + folder;
				std::string       folders;
				read_file( root + "/steamapps/libraryfolders.vdf", folders );

				std::vector< std::string > libraries = steam_library_folders( folders );
				libraries.insert( libraries.begin( ), root );

				for( const std::string& library : libraries ) {
					const std::string game = game_in_library( library );
					if( !game.empty( ) )
						return game;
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

		// the arguments as one text, for the core's restart, which starts this again with
		// them: kept apart by a character none of them holds (relaunch_linux.cpp).
		std::string restart_arguments( const std::vector< std::string >& command ) {
			std::string text;

			for( std::size_t index = 0; index < command.size( ); ++index )
				text += ( index ? "\x1f" : "" ) + command[ index ];

			return text;
		}

		// a staged update goes in before anything else; true when it did, and the new p2sr
		// has to run in place of this one.
		bool install_update( const std::string& client_folder, std::string& version ) {
			std::string   problem;
			const apply_t update = apply_update( client_folder, P2SR_VERSION, "p2sr", core_name, version, problem );
			if( update == apply_t::failed )
				write_log( "[p2sr] update %s couldn't be installed, the old files are back: %s", version.c_str( ),
				           problem.c_str( ) );

			if( update != apply_t::applied )
				return false;

			write_log( "[p2sr] update %s installed; starting it", version.c_str( ) );
			return true;
		}

		// Steam's container can't start inside itself, so a restart in there runs only the game's own part of the
		// command (docs/re/loader.md).
		void skip_container( std::vector< std::string >& command ) {
			if( !os::restarted_in_container( ) )
				return;

			command = linux_game_part( command );
			write_log( "[p2sr] a restart inside the game's container, which runs already: only what starts the game runs" );
		}

		// makes command start the game, with the default switches: without %command% (the
		// desktop entry, or a non-Steam game in Steam) the start script from Steam's
		// libraries goes in front. false when Portal 2 isn't installed.
		bool complete_command( std::vector< std::string >& command ) {
			std::size_t game_index = linux_game_index( command );
			if( game_index == command.size( ) ) {
				const std::string game = find_game_in_steam( );
				if( game.empty( ) )
					return false;

				add_linux_game( command, game );
				game_index = 0;
				write_log( "[p2sr] game from Steam's libraries: %s", game.c_str( ) );

				// steam_api needs the app id when Steam didn't start the game.
				os::set_environment_default( "SteamAppId", game_app_id );
				os::set_environment_default( "SteamGameId", game_app_id );
			}

			add_default_switches( command, game_index );
			return true;
		}

		// Steam's container mounts the folder of a preloaded library read-only. for the core that is the client's
		// folder, and by default the player's data is in it too, so both go on the container's list of writable
		// folders.
		void keep_writable( const std::string& client_folder, const std::string& data_folder ) {
			constexpr const char* list{ "PRESSURE_VESSEL_FILESYSTEMS_RW" };
			const std::string     listed = os::environment_variable( list );
			os::set_environment_variable( list, writable_folders( listed, client_folder, data_folder ) );
		}

		// the startup film covers the start, unless a restart brought one along. without a data folder the client doesn't
		// start, and nobody would end the film.
		void start_film( const std::string& client_folder, const std::string& data_folder, const std::string& game_folder,
		                 bool test_mode ) {
			if( data_folder.empty( ) || os::splash_plays( ) || !startup_film::plays( test_mode ) )
				return;

			// without the files the volume is at its default.
			std::string settings;
			std::string game_config;
			read_file( data_folder + "/" + settings_file_name, settings );
			read_file( game_folder + "/portal2/cfg/config.cfg", game_config );

			const std::int32_t volume = startup_film::read_volume( settings, game_config );
			if( os::start_splash( client_folder, data_folder, volume, { } ) )
				write_log( "[p2sr] the startup film plays" );
		}

		// becomes the command, with the core preloaded; returns only when that failed.
		int run_command( std::vector< std::string >& command, const std::string& core_path ) {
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

			return fail( "couldn't start " + command[ 0 ] + ": " + std::strerror( errno ) );
		}

		int boot( int argc, char** argv ) {
			// a test run's -p2sr_data, which the game gets too, else the player's folder.
			const launch_options_t options     = parse_launch_options( std::vector< std::string >( argv, argv + argc ) );
			const std::string      data_folder = os::user_data_folder( options.m_data );
			open_log( data_folder );
			write_log( "[p2sr] p2sr %s starting", P2SR_VERSION );

			const std::string self = os::executable_path( );
			if( self.empty( ) )
				return fail( "couldn't find its own path (/proc/self/exe)." );

			std::vector< std::string > command( argv + 1, argv + argc );
			write_log( "[p2sr] command: %s", joined( command ).c_str( ) );

			// a restart from the game: its last frame covers its place until this game's first is on screen.
			if( os::open_restart_cover( ) )
				write_log( "[p2sr] restart: the cover window shows the last frame of the game before" );
			else if( !os::restart_cover_problem( ).empty( ) )
				write_log( "[p2sr] restart: no cover window: %s", os::restart_cover_problem( ).c_str( ) );

			// or the startup film does, and goes on over this game.
			os::hand_over_splash( static_cast< std::uint32_t >( getpid( ) ) );

			// a restart from the game: the one it replaces holds the core, the game's files
			// and Steam's launch until it has exited.
			std::string waited;

			if( !os::wait_for_previous_game( os::previous_game_wait_ms, waited ) )
				return fail( "P2SR Client couldn't restart the game: " + waited +
				             ". Close Portal 2, then start P2SR Client again." );

			os::remember_boot( self, restart_arguments( command ) );

			// the new p2sr starts over with the same arguments. under a film that a restart brought along, an update waits for
			// the next plain start, as on Windows.
			const std::string client_folder = folder_of( self );
			std::string       version;

			if( !os::splash_plays( ) && install_update( client_folder, version ) ) {
				execv( ( client_folder + "/p2sr" ).c_str( ), argv );

				return fail( "the update to " + version + " was installed, but its p2sr couldn't start: " +
				             std::strerror( errno ) + ". Start P2SR Client again." );
			}

			const std::string core_path = client_folder + "/" + core_name;
			if( !file_exists( core_path ) )
				return fail( std::string( core_name ) + " is missing from " + client_folder +
				             ". Reinstall P2SR Client; p2sr and " + core_name + " belong in the same folder." );

			skip_container( command );

			if( !complete_command( command ) )
				return fail( "Portal 2 wasn't found. Install Portal 2 in Steam, then start P2SR Client again." );

			// after a game with instant savestates, ask whether this one has them too.
			const bool test_mode = !options.m_test_script.empty( );
			choose_instant_savestates( data_folder, test_mode );

			// the start script and the game's program are both in the game's folder.
			const std::string game_folder = folder_of( command[ linux_game_index( command ) ] );
			start_film( client_folder, data_folder, game_folder, test_mode );
			keep_writable( client_folder, data_folder );

			// LD_PRELOAD splits on spaces even inside quotes. The loader's search path accepts spaces.
			if( client_folder.find_first_of( ":;" ) != std::string::npos )
				return fail( "Move P2SR Client to a folder without a colon or semicolon in its path." );

			if( client_folder.find_first_of( " \t" ) != std::string::npos ) {
				const std::string previous = os::environment_variable( "LD_LIBRARY_PATH" );
				const std::string paths    = previous.empty( ) ? client_folder : client_folder + ":" + previous;
				if( setenv( "LD_LIBRARY_PATH", paths.c_str( ), 1 ) != 0 )
					return fail( std::string( "couldn't set LD_LIBRARY_PATH: " ) + std::strerror( errno ) );

				return run_command( command, core_name );
			}

			return run_command( command, core_path );
		}
	}
}

int main( int argc, char** argv ) {
	return p2sr::boot::boot( argc, argv );
}
