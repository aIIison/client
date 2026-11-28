#include "boot_launch.h"
#include "boot_log.h"

#include <unistd.h>

#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

// the Linux boot step. Steam runs `<client>/p2sr %command%`: we put the core
// in LD_PRELOAD, add the default switches after the game's start script and
// exec the command unchanged otherwise. The dynamic loader then initialises
// the core inside portal2_linux before the game's own code runs (see
// docs/re/loader.md); the core takes itself back out of LD_PRELOAD there, so
// processes the game starts don't inherit it.
namespace p2sr::boot {
	namespace {
		constexpr const char* core_name = "p2sr_core.so";

		// what %command% runs for Portal 2: the start script, or the game
		// binary when someone starts it directly.
		constexpr const char* game_programs[]{ "portal2.sh", "portal2_linux" };

		std::string base_name( const std::string& path ) {
			const std::size_t slash = path.rfind( '/' );

			return slash == std::string::npos ? path : path.substr( slash + 1 );
		}

		bool file_exists( const std::string& path ) {
			return access( path.c_str( ), F_OK ) == 0;
		}

		std::string read_file( const std::string& path ) {
			std::ifstream      file( path, std::ios::binary );
			std::ostringstream text;
			text << file.rdbuf( );

			return text.str( );
		}

		std::string own_path( ) {
			char          buffer[ PATH_MAX ]{ };
			const ssize_t length = readlink( "/proc/self/exe", buffer, sizeof( buffer ) - 1 );

			return length > 0 ? std::string( buffer, static_cast< std::size_t >( length ) ) : std::string( );
		}

		// the same rule tier0 uses for switches: compared without case.
		bool same_switch( const std::string& argument, const char* name ) {
			return strcasecmp( argument.c_str( ), name ) == 0;
		}

		// Portal 2's folder from Steam's libraries, for running p2sr without
		// %command%; empty when it isn't installed.
		std::string find_game_in_steam( ) {
			const char* home = std::getenv( "HOME" );
			if( !home || !home[ 0 ] )
				return { };

			const std::string roots[]{ std::string( home ) + "/.local/share/Steam", std::string( home ) + "/.steam/steam", std::string( home ) + "/.steam/root" };
			for( const std::string& root : roots ) {
				std::vector< std::string > libraries = steam_library_folders( read_file( root + "/steamapps/libraryfolders.vdf" ) );
				libraries.insert( libraries.begin( ), root );
				for( const std::string& library : libraries ) {
					const std::string install_dir = steam_install_dir( read_file( library + "/steamapps/appmanifest_" + game_app_id + ".acf" ) );
					if( install_dir.empty( ) )
						continue;

					const std::string folder = library + "/steamapps/common/" + install_dir;
					if( file_exists( folder + "/portal2.sh" ) )
						return folder;
				}
			}

			return { };
		}

		// the switches in default_switches that the game's arguments (those
		// after game_index) lack, put right after the game so the user's own
		// arguments keep the last word.
		void add_default_switches( std::vector< std::string >& command, std::size_t game_index ) {
			std::vector< std::string > missing;
			for( const char* name : default_switches ) {
				bool present = false;
				for( std::size_t index = game_index + 1; index < command.size( ) && !present; ++index )
					present = same_switch( command[ index ], name );
				if( !present )
					missing.emplace_back( name );
			}

			command.insert( command.begin( ) + static_cast< std::ptrdiff_t >( game_index + 1 ), missing.begin( ), missing.end( ) );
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

		int boot( int argc, char** argv ) {
			open_log( );
			write_log( "[p2sr] p2sr %s starting", P2SR_VERSION );

			const std::string self = own_path( );
			if( self.empty( ) )
				return fail( "couldn't find its own path (/proc/self/exe)." );

			std::vector< std::string > command( argv + 1, argv + argc );
			std::string                line;
			for( const std::string& argument : command )
				line += ( line.empty( ) ? "" : " " ) + argument;
			write_log( "[p2sr] command: %s", line.c_str( ) );

			const std::string client_folder = self.substr( 0, self.rfind( '/' ) );
			const std::string core_path     = client_folder + "/" + core_name;
			if( !file_exists( core_path ) )
				return fail( std::string( core_name ) + " is missing from " + client_folder + ". Reinstall P2SR Client; p2sr and " + core_name + " belong in the same folder." );

			// without %command%, the start script from Steam's libraries.
			if( command.empty( ) ) {
				const std::string game = find_game_in_steam( );
				if( game.empty( ) )
					return fail( "Portal 2 wasn't found. Start P2SR Client from Steam: set Portal 2's launch option (Properties, General, Launch Options) to\n    \"" + self + "\" %command%" );
				command.push_back( game + "/portal2.sh" );
				write_log( "[p2sr] game from Steam's libraries: %s", game.c_str( ) );

				// as on Windows: steam_api needs the app id when Steam didn't start the game.
				setenv( "SteamAppId", game_app_id, 0 );
				setenv( "SteamGameId", game_app_id, 0 );
			}

			// %command% may start with Steam's runtime or other tools; the
			// switches go after the game itself.
			std::size_t game_index = command.size( );
			for( std::size_t index = 0; index < command.size( ) && game_index == command.size( ); ++index ) {
				for( const char* program : game_programs ) {
					if( base_name( command[ index ] ) == program )
						game_index = index;
				}
			}
			if( game_index == command.size( ) ) {
				write_log( "[p2sr] no portal2.sh in the command; the default switches go at the end" );
				game_index = command.size( ) - 1;
			}
			add_default_switches( command, game_index );

			const std::string preload = preload_with( core_path );
			if( setenv( "LD_PRELOAD", preload.c_str( ), 1 ) != 0 )
				return fail( std::string( "couldn't set LD_PRELOAD: " ) + std::strerror( errno ) );

			line.clear( );
			for( const std::string& argument : command )
				line += ( line.empty( ) ? "" : " " ) + argument;
			write_log( "[p2sr] LD_PRELOAD=%s", preload.c_str( ) );
			write_log( "[p2sr] starting: %s", line.c_str( ) );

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
