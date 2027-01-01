#include "shell.h"

#include "desktop_linux.h"
#include "library_functions_linux.h"

#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

namespace p2sr::os {
	namespace {
		// waits for a child to end, so no zombie stays behind.
		void reap( pid_t child ) {
			int status{ };
			waitpid( child, &status, 0 );
		}

		// xdg-open picks the desktop's browser or file manager. it gets a session of
		// its own and is reaped on a thread that ends with it: the game never waits.
		bool xdg_open( const std::string& target ) {
			std::vector< std::string > environment = desktop_environment( );
			std::vector< char* >       envp;

			for( std::string& entry : environment )
				envp.push_back( entry.data( ) );

			envp.push_back( nullptr );

			std::string program{ find_desktop_program( "xdg-open" ) };
			std::string argument{ target };
			if( program.empty( ) )
				return false;

			char* argv[]{ program.data( ), argument.data( ), nullptr };

			posix_spawnattr_t attributes;

			if( posix_spawnattr_init( &attributes ) != 0 )
				return false;

			// its own session, where the C library offers it (glibc 2.26 on).
#ifdef POSIX_SPAWN_SETSID
			posix_spawnattr_setflags( &attributes, POSIX_SPAWN_SETSID );
#endif

			pid_t     child{ };
			const int spawned = posix_spawn( &child, program.c_str( ), nullptr, &attributes, argv, envp.data( ) );
			posix_spawnattr_destroy( &attributes );

			if( spawned != 0 )
				return false;

			try {
				std::thread{ &reap, child }.detach( );
			} catch( ... ) {
				// the child still runs; it is reaped when the game exits.
			}

			return true;
		}

		// a function of the game's own SDL2, or null.
		template < typename function_t >
		function_t sdl_function( const char* name ) noexcept {
			function_t function;
			find_function( loaded_library( sdl_library ), name, function );

			return function;
		}

		// what is there has to be of that type.
		bool open_path( const char* path, std::filesystem::file_type type ) {
			if( !path || !path[ 0 ] )
				return false;

			std::error_code error;
			const bool      there = std::filesystem::status( std::filesystem::u8path( path ), error ).type( ) == type;

			return there && xdg_open( path );
		}
	}

	bool open_url( const char* url ) {
		return web_url( url ) && xdg_open( url );
	}

	bool open_folder( const char* path ) {
		return open_path( path, std::filesystem::file_type::directory );
	}

	bool open_text_file( const char* path ) {
		return open_path( path, std::filesystem::file_type::regular );
	}

	// the game's own SDL2 holds the clipboard.
	bool copy_text( const char* text ) {
		using set_clipboard_fn_t        = int ( * )( const char* text );
		static const auto set_clipboard = sdl_function< set_clipboard_fn_t >( "SDL_SetClipboardText" );

		return text && set_clipboard && set_clipboard( text ) == 0;
	}

	// SDL hands out a copy of the text that it allocated; SDL_free gives it back.
	bool paste_text( std::string& out ) {
		using get_clipboard_fn_t        = char* (*)( );
		using free_fn_t                 = void ( * )( void* memory );
		static const auto get_clipboard = sdl_function< get_clipboard_fn_t >( "SDL_GetClipboardText" );
		static const auto sdl_free      = sdl_function< free_fn_t >( "SDL_free" );

		out.clear( );

		if( !get_clipboard || !sdl_free )
			return false;

		char* text = get_clipboard( );
		if( !text )
			return false;

		out = text;
		sdl_free( text );

		return !out.empty( );
	}

	std::string downloads_folder( ) {
		const char* home   = std::getenv( "HOME" );
		const char* config = std::getenv( "XDG_CONFIG_HOME" );
		if( !home || home[ 0 ] != '/' )
			return { };

		// the desktop keeps a list of the player's folders: XDG_DOWNLOAD_DIR="$HOME/Downloads".
		constexpr std::string_view name{ "XDG_DOWNLOAD_DIR=\"" };
		constexpr std::string_view home_name{ "$HOME" };

		// it is with the player's other configs.
		const std::string configs = config && config[ 0 ] == '/' ? config : std::string{ home } + "/.config";
		std::ifstream     list{ configs + "/user-dirs.dirs" };

		for( std::string line; std::getline( list, line ); ) {
			if( line.compare( 0, name.size( ), name ) != 0 )
				continue;

			// up to the closing quote, from the player's home.
			std::string folder = line.substr( name.size( ) );
			folder.erase( std::min( folder.find( '"' ), folder.size( ) ) );
			if( folder.compare( 0, home_name.size( ), home_name ) == 0 )
				folder.replace( 0, home_name.size( ), home );

			return folder;
		}

		return std::string{ home } + "/Downloads";
	}
}
