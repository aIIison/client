#include "window.h"

#include "app_icon.h"

#include <dlfcn.h>

#include <atomic>
#include <cstdint>

// on Linux the game's window is an SDL2 window (launcher.so creates it; see
// docs/re/loader.md). Its events are routed through an SDL event filter,
// chained to any filter that was there before: SDL calls the filter as each
// event is queued, and an event the filter drops never reaches the game.
// SDL2 is the game's own copy, found already loaded; nothing is linked.
namespace p2sr::os {
	namespace {
		using event_filter_fn_t = int ( * )( void* data, void* event );

		struct sdl_t {
			void ( *m_set_event_filter )( event_filter_fn_t filter, void* data );
			int ( *m_get_event_filter )( event_filter_fn_t* filter, void** data );
			std::uint32_t ( *m_get_window_id )( void* window );
			void ( *m_get_window_size )( void* window, int* width, int* height );
			// optional: only the window icon needs them.
			void* ( *m_create_surface_from )( void* pixels, int width, int height, int depth, int pitch, std::uint32_t r, std::uint32_t g, std::uint32_t b,
			                                  std::uint32_t a );
			void ( *m_set_window_icon )( void* window, void* surface );
			void ( *m_free_surface )( void* surface );
		};

		sdl_t             g_sdl{ };
		input_fn_t        g_listener{ };
		void*             g_context{ };
		std::uint32_t     g_window_id{ };
		event_filter_fn_t g_previous_filter{ };
		void*             g_previous_data{ };
		std::atomic_bool  g_active{ };
		bool              g_subscribed{ };

		// the process's SDL2, if the game (or the sandbox) loaded one.
		bool load_sdl( ) noexcept {
			if( g_sdl.m_set_event_filter )
				return true;

			void* library = dlopen( "libSDL2-2.0.so.0", RTLD_NOW | RTLD_NOLOAD );
			if( !library )
				return false;

			sdl_t sdl{ };
			sdl.m_set_event_filter    = reinterpret_cast< decltype( sdl.m_set_event_filter ) >( dlsym( library, "SDL_SetEventFilter" ) );
			sdl.m_get_event_filter    = reinterpret_cast< decltype( sdl.m_get_event_filter ) >( dlsym( library, "SDL_GetEventFilter" ) );
			sdl.m_get_window_id       = reinterpret_cast< decltype( sdl.m_get_window_id ) >( dlsym( library, "SDL_GetWindowID" ) );
			sdl.m_get_window_size     = reinterpret_cast< decltype( sdl.m_get_window_size ) >( dlsym( library, "SDL_GetWindowSize" ) );
			sdl.m_create_surface_from = reinterpret_cast< decltype( sdl.m_create_surface_from ) >( dlsym( library, "SDL_CreateRGBSurfaceFrom" ) );
			sdl.m_set_window_icon     = reinterpret_cast< decltype( sdl.m_set_window_icon ) >( dlsym( library, "SDL_SetWindowIcon" ) );
			sdl.m_free_surface        = reinterpret_cast< decltype( sdl.m_free_surface ) >( dlsym( library, "SDL_FreeSurface" ) );

			// the game keeps SDL loaded for its whole life, so the reference
			// NOLOAD took is simply never released.
			if( !sdl.m_set_event_filter || !sdl.m_get_event_filter || !sdl.m_get_window_id || !sdl.m_get_window_size )
				return false;

			g_sdl = sdl;
			return true;
		}

		int filter( void* data, void* event ) {
			static_cast< void >( data );
			if( g_active.load( std::memory_order_acquire ) ) {
				input_event_t events[ 8 ];
				const int     count    = decode_sdl_event( event, g_window_id, events, 8 );
				bool          consumed = false;
				for( int index = 0; index < count; ++index )
					consumed = ( g_listener( g_context, events[ index ] ) && !always_reaches_game( events[ index ].m_kind ) ) || consumed;
				if( consumed )
					return 0;
			}

			return g_previous_filter ? g_previous_filter( g_previous_data, event ) : 1;
		}
	}

	bool subscribe_window_input( void* window, input_fn_t listener, void* context ) noexcept {
		if( !window || !listener || g_subscribed || !load_sdl( ) )
			return false;

		const std::uint32_t id = g_sdl.m_get_window_id( window );
		if( id == 0 )
			return false;

		g_listener  = listener;
		g_context   = context;
		g_window_id = id;
		g_active.store( true, std::memory_order_release );

		event_filter_fn_t previous{ };
		void*             previous_data{ };
		if( !g_sdl.m_get_event_filter( &previous, &previous_data ) )
			previous = nullptr;
		// re-subscribing after an unsubscribe that couldn't take the filter
		// back finds ours still in place; it must not chain to itself.
		if( previous != &filter ) {
			g_previous_filter = previous;
			g_previous_data   = previous_data;
			g_sdl.m_set_event_filter( &filter, nullptr );
		}
		g_subscribed = true;

		return true;
	}

	void unsubscribe_window_input( ) noexcept {
		if( !g_subscribed )
			return;

		g_active.store( false, std::memory_order_release );
		g_subscribed = false;

		// only take the filter back if nobody replaced it after us; if they
		// did, ours stays in their chain and passes everything through.
		event_filter_fn_t current{ };
		void*             current_data{ };
		if( g_sdl.m_get_event_filter( &current, &current_data ) && current == &filter ) {
			g_sdl.m_set_event_filter( g_previous_filter, g_previous_data );
			g_previous_filter = nullptr;
			g_previous_data   = nullptr;
		}
	}

	bool set_window_icon( void* window ) noexcept {
		if( !window || !load_sdl( ) || !g_sdl.m_create_surface_from || !g_sdl.m_set_window_icon || !g_sdl.m_free_surface )
			return false;

		// SDL copies the pixels into the window's icon, so the surface over
		// the embedded bytes is freed at once. the masks read the bytes as
		// R, G, B, A in memory (little-endian).
		void* surface = g_sdl.m_create_surface_from( const_cast< std::uint8_t* >( app_icon_rgba ), app_icon_size, app_icon_size, 32, app_icon_size * 4, 0x000000ffu,
		                                             0x0000ff00u, 0x00ff0000u, 0xff000000u );
		if( !surface )
			return false;

		g_sdl.m_set_window_icon( window, surface );
		g_sdl.m_free_surface( surface );

		return true;
	}

	bool post_letter_key( void*, char ) noexcept {
		return false;
	}

	bool window_client_size( void* window, std::int32_t& width, std::int32_t& height ) noexcept {
		if( !window || !load_sdl( ) )
			return false;

		int w{ }, h{ };
		g_sdl.m_get_window_size( window, &w, &h );
		width  = w;
		height = h;

		return w > 0 && h > 0;
	}
}
