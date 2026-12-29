#include "window.h"

#include "library_functions_linux.h"
#include "x11_types_linux.h"

#include <cstdint>
#include <utility>

// the game's window goes back to its place after borderless and fullscreen. the engine centers it before its size and its
// frame are back, and each window manager makes something else of that (docs/re/window_place.md).
namespace p2sr::os {
	namespace {
		// SDL_WindowFlags of SDL2's public, stable ABI (SDL_video.h).
		constexpr std::uint32_t sdl_window_fullscreen{ 0x1 };
		constexpr std::uint32_t sdl_window_borderless{ 0x10 };

		// Xlib's own values (X11/X.h).
		constexpr int  client_message{ 33 };            // ClientMessage
		constexpr long to_window_manager{ 0x3 << 19 };  // SubstructureNotifyMask | SubstructureRedirectMask

		// _NET_MOVERESIZE_WINDOW's first value: x and y are given, by the program itself, and are the content's place
		// (StaticGravity), so the frame doesn't matter.
		constexpr long move_content{ 10 | 1 << 8 | 1 << 9 | 1 << 12 };

		// XClientMessageEvent, in an XEvent's size.
		struct x_client_message_t {
			int           m_type{ client_message };
			unsigned long m_serial{ };
			int           m_send_event{ };
			void*         m_display{ };
			xid_t         m_window{ };
			xid_t         m_message{ };
			int           m_format{ 32 };
			long          m_values[ 5 ]{ };
			long          m_rest[ 12 ]{ };
		};
		static_assert( sizeof( x_client_message_t ) == 24 * sizeof( long ) );

		struct functions_t {
			std::uint32_t ( *m_flags )( void* window );
			void ( *m_position )( void* window, int* x, int* y );
			void ( *m_size )( void* window, int* width, int* height );
			int ( *m_window_info )( void* window, sdl_window_info_t* info );

			unsigned long ( *m_root )( void* display );
			xid_t ( *m_atom )( void* display, const char* name, int only_if_exists );
			int ( *m_send_event )( void* display, xid_t window, int propagate, long mask, x_client_message_t* event );
			int ( *m_flush )( void* display );
		};

		// the content's place and size, without the frame.
		struct place_t {
			int m_x;
			int m_y;
			int m_width;
			int m_height;
		};

		place_t g_place{ };  // as an ordinary window; no size before the first one
		bool    g_away{ };   // borderless or fullscreen since then

		bool load( functions_t& functions ) noexcept {
			void* const sdl = loaded_library( sdl_library );
			void* const x11 = loaded_library( "libX11.so.6" );

			return find_function( sdl, "SDL_GetWindowFlags", functions.m_flags ) &&
			       find_function( sdl, "SDL_GetWindowPosition", functions.m_position ) &&
			       find_function( sdl, "SDL_GetWindowSize", functions.m_size ) &&
			       find_function( sdl, "SDL_GetWindowWMInfo", functions.m_window_info ) &&
			       find_function( x11, "XDefaultRootWindow", functions.m_root ) &&
			       find_function( x11, "XInternAtom", functions.m_atom ) &&
			       find_function( x11, "XSendEvent", functions.m_send_event ) &&
			       find_function( x11, "XFlush", functions.m_flush );
		}

		// asks the window manager, which does it after what the engine asked for. SDL_SetWindowPosition would count with
		// the frame that the window had while it was borderless.
		void move_window( const functions_t& functions, void* window, const place_t& place ) noexcept {
			sdl_window_info_t info;
			if( !functions.m_window_info( window, &info ) || info.m_system != sdl_on_x11 )
				return;

			x_client_message_t message;
			message.m_window      = info.m_window;
			message.m_message     = functions.m_atom( info.m_display, "_NET_MOVERESIZE_WINDOW", 0 );
			message.m_values[ 0 ] = move_content;
			message.m_values[ 1 ] = place.m_x;
			message.m_values[ 2 ] = place.m_y;

			functions.m_send_event( info.m_display, functions.m_root( info.m_display ), 0, to_window_manager, &message );
			functions.m_flush( info.m_display );
		}
	}

	void keep_window_place( void* window ) noexcept {
		if( !window )
			return;

		// the window is SDL's, so SDL and Xlib are there.
		static functions_t functions{ };
		static const bool  loaded = load( functions );

		if( !loaded )
			return;

		// without its frame or over the whole screen, its place isn't the player's.
		if( functions.m_flags( window ) & ( sdl_window_fullscreen | sdl_window_borderless ) ) {
			g_away = true;
			return;
		}

		place_t place{ };
		functions.m_position( window, &place.m_x, &place.m_y );
		functions.m_size( window, &place.m_width, &place.m_height );

		// just back, and as large as before? a new size stays where the engine put it.
		const bool back      = std::exchange( g_away, false );
		const bool same_size = place.m_width == g_place.m_width && place.m_height == g_place.m_height;

		if( back && same_size )
			move_window( functions, window, g_place );
		else
			g_place = place;
	}
}
