#include "boot_film.h"
#include "boot_instant.h"
#include "boot_launch.h"
#include "boot_log.h"
#include "dialog.h"
#include "files.h"
#include "http.h"
#include "os.h"
#include "p2sr_version.h"
#include "relaunch.h"
#include "restart_cover.h"
#include "restart_cover_linux.h"
#include "splash.h"
#include "steam_folders_linux.h"
#include "taskbar.h"
#include "text.h"
#include "user_data.h"

#include <unistd.h>

#include <algorithm>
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

		constexpr const char* needs_linux_game =
		    "P2SR Client needs the Linux version of Portal 2, and this one is for Proton. In Steam, open Portal 2 > "
		    "Properties > Compatibility and turn the compatibility tool off. Once Steam has the Linux version, start P2SR "
		    "Client again.";

		bool file_exists( const std::string& path ) {
			return access( path.c_str( ), F_OK ) == 0;
		}

		// Portal 2's folder in one of Steam's libraries, when the program is in it; else empty.
		std::string game_in_library( const std::string& library, const char* program ) {
			std::string manifest;
			read_file( library + "/steamapps/appmanifest_" + game_app_id + ".acf", manifest );

			const std::string install_dir = steam_install_dir( manifest );
			if( install_dir.empty( ) )
				return { };

			const std::string folder = library + "/steamapps/common/" + install_dir;
			return file_exists( folder + "/" + program ) ? folder : std::string{ };
		}

		// every folder Steam may have games in: its own, and the libraries listed there.
		std::vector< std::string > steam_libraries( ) {
			const char* home = std::getenv( "HOME" );
			if( !home || !home[ 0 ] )
				return { };

			std::vector< std::string > libraries;

			for( const char* folder : os::steam_folders ) {
				// a missing file reads as empty: no libraries but Steam's own folder.
				const std::string root = std::string{ home } + folder;
				std::string       folders;
				read_file( root + "/steamapps/libraryfolders.vdf", folders );

				const std::vector< std::string > listed = steam_library_folders( folders );
				libraries.push_back( root );
				libraries.insert( libraries.end( ), listed.begin( ), listed.end( ) );
			}

			return libraries;
		}

		// for running p2sr without %command%: the folder with Portal 2's start script, or with its program for Windows.
		std::string find_game_in_steam( const char* program ) {
			for( const std::string& library : steam_libraries( ) ) {
				const std::string game = game_in_library( library, program );
				if( !game.empty( ) )
					return game;
			}

			return { };
		}

		// the script that starts a program with Steam's libraries; empty when Steam hasn't installed them.
		std::string find_steam_runtime( ) {
			for( const std::string& library : steam_libraries( ) ) {
				const std::string script = library + os::steam_runtime_tool + "/steam-runtime/run.sh";
				if( file_exists( script ) )
					return script;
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

		// a reason the game can't start: logged, printed for a start from a terminal, and shown in one dialog.
		int fail( std::string message ) {
			write_log( "[p2sr] error: %s", message.c_str( ) );

			if( !log_path( ).empty( ) )
				message += "\n\nThe log is at " + log_path( ) + ".";

			std::fprintf( stderr, "p2sr: %s\n", message.c_str( ) );

			// a restart's cover or the startup film would hide the dialog.
			os::close_restart_cover( );
			os::close_splash( );
			os::show_error( "P2SR Client", message );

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
				const std::string game = find_game_in_steam( linux_game_programs[ 0 ] );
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

		// whether Steam was closed: its process's number stays behind in this file. the game's steam_api looks there, too, and
		// without Steam the game closes again at once. SteamGameId says that Steam itself starts the game.
		bool steam_was_closed( ) {
			if( !os::environment_variable( "SteamGameId" ).empty( ) )
				return false;

			std::string process;
			read_file( os::environment_variable( "HOME" ) + "/.steam/steam.pid", process );
			process = process.substr( 0, process.find( '\n' ) );

			return !process.empty( ) && !file_exists( "/proc/" + process );
		}

		// becomes the command; returns only when that failed.
		void become( std::vector< std::string >& command ) {
			std::vector< char* > arguments;

			for( std::string& argument : command )
				arguments.push_back( argument.data( ) );

			arguments.push_back( nullptr );
			execvp( arguments[ 0 ], arguments.data( ) );
		}

		// updates come through a 32-bit libcurl, which few systems have. Steam's runtime has one, so without it p2sr starts
		// over in there, once (docs/re/loader.md, "Outside of the container"). returns why it didn't, for the log: that
		// opens only afterwards, or the second start would move the last game's log away.
		std::string start_over_with_libcurl( const std::string& self, const std::vector< std::string >& command ) {
			if( os::http_available( ) )
				return { };

			const std::string script = find_steam_runtime( );
			const bool        inside = os::environment_variable( "STEAM_RUNTIME" ) == folder_of( script );
			if( script.empty( ) || inside )
				return "no 32-bit libcurl: updates wait until the game runs";

			std::vector< std::string > again{ script, self };
			again.insert( again.end( ), command.begin( ), command.end( ) );

			become( again );
			return std::string( "no 32-bit libcurl, and starting over in Steam's runtime failed: " ) + std::strerror( errno );
		}

		// what this system lacks, the game takes from Steam's runtime, as in a start by Steam. one missing library would
		// end the game at its start, another one silences the voice lines (docs/re/loader.md, "Outside of the container").
		void give_steam_runtime( std::vector< std::string >& command ) {
			const bool in_container = file_exists( "/run/pressure-vessel" );
			if( in_container || !lacks_steam_runtime( command ) )
				return;

			const std::string script = find_steam_runtime( );
			if( script.empty( ) ) {
				write_log( "[p2sr] Steam Linux Runtime 1.0 isn't installed in Steam: the game has only this system's libraries" );
				return;
			}

			add_steam_runtime( command, script );
			write_log( "[p2sr] the game starts in Steam's runtime: %s", script.c_str( ) );
		}

		// Steam's container mounts the folder of a preloaded library read-only. for the core that is the client's
		// folder, and by default the player's data is in it too, so both go on the container's list of writable
		// folders.
		void keep_writable( const std::string& client_folder, const std::string& data_folder ) {
			constexpr const char* list{ "PRESSURE_VESSEL_FILESYSTEMS_RW" };
			const std::string     listed = os::environment_variable( list );
			os::set_environment_variable( list, writable_folders( listed, client_folder, data_folder ) );
		}

		// an update is in place: the new p2sr starts over with the same arguments, in this process.
		int start_updated( const std::string& client_folder, const std::string& version, char** argv ) {
			execv( ( client_folder + "/p2sr" ).c_str( ), argv );

			return fail( "the update to " + version + " was installed, but its p2sr couldn't start: " +
			             std::strerror( errno ) + ". Start P2SR Client again." );
		}

		// starts the game, with the core preloaded; returns only when that failed.
		int run_command( std::vector< std::string >& command, const std::string& core_path ) {
			const std::string preload = preload_with( core_path );
			if( setenv( "LD_PRELOAD", preload.c_str( ), 1 ) != 0 )
				return fail( std::string( "couldn't set LD_PRELOAD: " ) + std::strerror( errno ) );

			write_log( "[p2sr] LD_PRELOAD=%s", preload.c_str( ) );
			write_log( "[p2sr] starting: %s", joined( command ).c_str( ) );

			become( command );
			return fail( "couldn't start " + command[ 0 ] + ": " + std::strerror( errno ) );
		}

		int boot( int argc, char** argv ) {
			// a test run's -p2sr_data, which the game gets too, else the player's folder.
			const launch_options_t options     = parse_launch_options( std::vector< std::string >( argv, argv + argc ) );
			const std::string      data_folder = os::user_data_folder( options.m_data );

			std::vector< std::string > command( argv + 1, argv + argc );
			const std::string          self       = os::executable_path( );
			const std::string          no_libcurl = self.empty( ) ? std::string{ } : start_over_with_libcurl( self, command );

			open_log( data_folder );
			write_log( "[p2sr] p2sr %s starting", P2SR_VERSION );
			write_log( "[p2sr] command: %s", joined( command ).c_str( ) );
			if( !no_libcurl.empty( ) )
				write_log( "[p2sr] %s", no_libcurl.c_str( ) );

			if( self.empty( ) )
				return fail( "couldn't find its own path (/proc/self/exe)." );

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

			// an update that waits goes in first. under a film that plays already it waits on, as on Windows.
			const std::string client_folder = folder_of( self );
			std::string       version;
			if( !os::splash_plays( ) && install_staged( client_folder, update_check::linux_package, version ) )
				return start_updated( client_folder, version, argv );

			const std::string core_path = client_folder + "/" + core_name;
			if( !file_exists( core_path ) )
				return fail( std::string( core_name ) + " is missing from " + client_folder +
				             ". Reinstall P2SR Client; p2sr and " + core_name + " belong in the same folder." );

			skip_container( command );

			// Steam's line for Proton starts the game for Windows, which can't load the client.
			if( std::any_of( command.begin( ), command.end( ), &game_executable ) )
				return fail( needs_linux_game );

			if( steam_was_closed( ) )
				return fail( "Steam isn't running. Start Steam, then start P2SR Client again." );

			if( !complete_command( command ) ) {
				const bool for_proton = !find_game_in_steam( game_executable_name ).empty( );
				return fail( for_proton ? needs_linux_game
				                        : "Portal 2 wasn't found. Install Portal 2 in Steam, then start P2SR Client again." );
			}

			give_steam_runtime( command );

			// the start script and the game's program are both in the game's folder.
			const folders_t folders{ client_folder, data_folder, folder_of( command[ linux_game_index( command ) ] ) };

			// after a game with instant savestates, ask whether this one has them too.
			const bool test_mode  = !options.m_test_script.empty( );
			const bool film_asked = choose_instant_savestates( folders, test_mode );
			const bool film       = film_asked || start_film( folders, test_mode );

			// the request reads the environment, which the steps before and after it change, so nothing goes on beside it.
			FilmUpdate update{ folders, update_check::linux_package, test_mode, film };
			if( update.install( film, version ) )
				return start_updated( client_folder, version, argv );

			keep_writable( client_folder, data_folder );
			os::claim_taskbar_button( );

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
