#include "shell.h"

#include <dlfcn.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

extern char** environ;

namespace p2sr::os {
	namespace {
		// the environment for a desktop program: the game's own runs under
		// the Steam Runtime, whose libraries and overlay would be loaded into
		// the file manager or browser too. LD_PRELOAD goes, and the library
		// path is the one the runtime saved from before it started, if any.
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

		// xdg-open picks the desktop's browser or file manager. it is started
		// in a session of its own and reaped on a thread that ends with it,
		// so the game thread never waits and no zombie stays behind.
		bool xdg_open( const std::string& target ) {
			std::vector< std::string > environment = desktop_environment( );
			std::vector< char* >       envp;
			for( std::string& entry : environment )
				envp.push_back( entry.data( ) );
			envp.push_back( nullptr );

			std::string program{ "xdg-open" };
			std::string argument{ target };
			char*       argv[]{ program.data( ), argument.data( ), nullptr };

			posix_spawnattr_t attributes;
			if( posix_spawnattr_init( &attributes ) != 0 )
				return false;
			// its own session, where the C library offers it (glibc 2.26 on).
#ifdef POSIX_SPAWN_SETSID
			posix_spawnattr_setflags( &attributes, POSIX_SPAWN_SETSID );
#endif

			pid_t     child{ };
			const int spawned = posix_spawnp( &child, program.c_str( ), nullptr, &attributes, argv, envp.data( ) );
			posix_spawnattr_destroy( &attributes );
			if( spawned != 0 )
				return false;

			try {
				std::thread{ [ child ] {
					int status{ };
					waitpid( child, &status, 0 );
				} }.detach( );
			} catch( ... ) {
				// the child still runs; it is reaped when the game exits.
			}

			return true;
		}

		// a function of the game's own SDL2, found already loaded; null when it isn't.
		void* sdl_function( const char* name ) {
			void* library = dlopen( "libSDL2-2.0.so.0", RTLD_NOW | RTLD_NOLOAD );
			return library ? dlsym( library, name ) : nullptr;
		}
	}

	bool open_url( const char* url ) {
		return web_url( url ) && xdg_open( url );
	}

	bool open_folder( const char* path ) {
		if( !path || !path[ 0 ] )
			return false;

		std::error_code error;
		if( !std::filesystem::is_directory( std::filesystem::u8path( path ), error ) )
			return false;

		return xdg_open( path );
	}

	// the game's own SDL2 holds the clipboard; found already loaded, like
	// window_linux.cpp's, and never released.
	bool copy_text( const char* text ) {
		using set_clipboard_fn_t                      = int ( * )( const char* text );
		static const set_clipboard_fn_t set_clipboard = reinterpret_cast< set_clipboard_fn_t >( sdl_function( "SDL_SetClipboardText" ) );

		return text && set_clipboard && set_clipboard( text ) == 0;
	}

	// SDL hands out a copy of the text that it allocated; SDL_free gives it back.
	bool paste_text( std::string& out ) {
		using get_clipboard_fn_t                      = char* (*)( );
		using free_fn_t                               = void ( * )( void* memory );
		static const get_clipboard_fn_t get_clipboard = reinterpret_cast< get_clipboard_fn_t >( sdl_function( "SDL_GetClipboardText" ) );
		static const free_fn_t          sdl_free      = reinterpret_cast< free_fn_t >( sdl_function( "SDL_free" ) );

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
}
