#include "window.h"

#include "app_icon.h"
#include "keyboard_layout_sdl.h"
#include "library_functions_linux.h"

#include <atomic>
#include <cstdint>
#include <cstring>

// on Linux the game's window is an SDL2 window (docs/re/loader.md). its events are routed through an
// SDL event filter, chained to any filter that was there before: SDL calls it as each event is queued,
// and an event it drops never reaches the game. SDL2 is the game's own copy, found already loaded.
namespace p2sr::os {
	namespace {
		using event_filter_fn_t = int ( * )( void* data, void* event );

		struct sdl_t {
			void ( *m_set_event_filter )( event_filter_fn_t filter, void* data );
			int ( *m_get_event_filter )( event_filter_fn_t* filter, void** data );
			std::uint32_t ( *m_get_window_id )( void* window );
			void ( *m_get_window_size )( void* window, int* width, int* height );

			// optional: only the window icon needs them.
			void* ( *m_create_surface_from )( void* pixels, int width, int height, int depth, int pitch,
			                                  std::uint32_t r, std::uint32_t g, std::uint32_t b, std::uint32_t a );
			void ( *m_set_window_icon )( void* window, void* surface );
			void ( *m_free_surface )( void* surface );

			// optional: only post_test_key (game tests) needs it.
			int ( *m_push_event )( void* event );

			// optional: without it a key is what it types.
			key_from_scancode_fn_t m_key_from_scancode;
		};

		sdl_t             g_sdl{ };
		input_fn_t        g_listener{ };
		void*             g_context{ };
		std::uint32_t     g_window_id{ };
		sdl_layout_t      g_layout{ };
		event_filter_fn_t g_previous_filter{ };
		void*             g_previous_data{ };
		std::atomic_bool  g_active{ };
		bool              g_subscribed{ };
		std::uint32_t     g_game_buttons{ };  // the mouse buttons the game holds, a bit for each m_button

		// the process's SDL2, if the game (or the sandbox) loaded one.
		bool load_sdl( ) noexcept {
			if( g_sdl.m_set_event_filter )
				return true;

			void* const library = loaded_library( sdl_library );
			sdl_t       sdl{ };

			find_function( library, "SDL_SetEventFilter", sdl.m_set_event_filter );
			find_function( library, "SDL_GetEventFilter", sdl.m_get_event_filter );
			find_function( library, "SDL_GetWindowID", sdl.m_get_window_id );
			find_function( library, "SDL_GetWindowSize", sdl.m_get_window_size );
			find_function( library, "SDL_CreateRGBSurfaceFrom", sdl.m_create_surface_from );
			find_function( library, "SDL_SetWindowIcon", sdl.m_set_window_icon );
			find_function( library, "SDL_FreeSurface", sdl.m_free_surface );
			find_function( library, "SDL_PushEvent", sdl.m_push_event );
			find_function( library, "SDL_GetKeyFromScancode", sdl.m_key_from_scancode );

			if( !sdl.m_set_event_filter || !sdl.m_get_event_filter || !sdl.m_get_window_id || !sdl.m_get_window_size )
				return false;

			g_sdl = sdl;
			return true;
		}

		// whether a mouse button that the game holds comes up. it has to hear of that: it drops the next press of a button
		// that it still holds.
		bool game_button_up( const input_event_t& event ) noexcept {
			return event.m_kind == input_kind_t::mouse_up && ( g_game_buttons & ( 1u << event.m_button ) ) != 0;
		}

		// an event goes to the game.
		void pass_button( const input_event_t& event ) noexcept {
			if( event.m_kind == input_kind_t::mouse_down )
				g_game_buttons |= 1u << event.m_button;
			else if( event.m_kind == input_kind_t::mouse_up )
				g_game_buttons &= ~( 1u << event.m_button );
		}

		// hands an event to the listener, which hears all of its parts; true when one
		// of them must not reach the game.
		bool consumed( const void* event ) {
			input_event_t events[ 8 ];
			const int     count = decode_sdl_event( event, g_window_id, g_layout, events, 8 );
			bool          any   = false;

			for( int index = 0; index < count; ++index ) {
				const bool taken   = g_listener( g_context, events[ index ] );
				const bool reaches = always_reaches_game( events[ index ].m_kind ) || game_button_up( events[ index ] );

				if( taken && !reaches )
					any = true;
				else
					pass_button( events[ index ] );
			}

			return any;
		}

		int filter( void*, void* event ) {
			if( g_active.load( std::memory_order_acquire ) && consumed( event ) )
				return 0;

			return g_previous_filter ? g_previous_filter( g_previous_data, event ) : 1;
		}

		// one key event in SDL2's stable layout, the one decode_sdl_event reads.
		// SDL_PushEvent stamps the time and runs the event filters, as for a key from
		// the keyboard; it returns 1 when the event was queued.
		bool push_key( std::uint32_t window, char key, bool pressed ) noexcept {
			const std::uint32_t type    = pressed ? 0x300 : 0x301;  // SDL_KEYDOWN, SDL_KEYUP
			const std::int32_t  keycode = key;                      // its lowercase character

			// SDL_SCANCODE_RETURN is 40, ESCAPE 41, and A is 4.
			std::int32_t scancode = key == enter_character ? 40 : 41;
			if( key >= 'a' )
				scancode = 4 + ( key - 'a' );

			alignas( 8 ) std::uint8_t event[ 56 ]{ };
			std::memcpy( event, &type, sizeof( type ) );
			std::memcpy( event + 8, &window, sizeof( window ) );
			event[ 12 ] = pressed ? 1 : 0;
			std::memcpy( event + 16, &scancode, sizeof( scancode ) );
			std::memcpy( event + 20, &keycode, sizeof( keycode ) );

			return g_sdl.m_push_event( event ) == 1;
		}

		// Mouse 4 in SDL2's layout: the first side button is the fourth.
		bool push_mouse4( std::uint32_t window, bool pressed ) noexcept {
			const std::uint32_t type = pressed ? 0x401 : 0x402;  // SDL_MOUSEBUTTONDOWN, SDL_MOUSEBUTTONUP

			alignas( 8 ) std::uint8_t event[ 56 ]{ };
			std::memcpy( event, &type, sizeof( type ) );
			std::memcpy( event + 8, &window, sizeof( window ) );
			event[ 16 ] = 4;
			event[ 17 ] = pressed ? 1 : 0;
			event[ 18 ] = 1;  // a single click

			return g_sdl.m_push_event( event ) == 1;
		}

		// what a letter types comes as an event of its own, SDL_TEXTINPUT.
		bool push_text( std::uint32_t window, char letter ) noexcept {
			constexpr std::uint32_t type{ 0x303 };

			alignas( 8 ) std::uint8_t event[ 56 ]{ };
			std::memcpy( event, &type, sizeof( type ) );
			std::memcpy( event + 8, &window, sizeof( window ) );
			event[ 12 ] = static_cast< std::uint8_t >( letter );

			return g_sdl.m_push_event( event ) == 1;
		}
	}

	bool subscribe_window_input( void* window, input_fn_t listener, void* context ) noexcept {
		if( !window || !listener || g_subscribed || !load_sdl( ) )
			return false;

		const std::uint32_t id = g_sdl.m_get_window_id( window );
		if( id == 0 )
			return false;

		g_listener     = listener;
		g_context      = context;
		g_window_id    = id;
		g_game_buttons = 0;
		g_layout       = g_sdl.m_key_from_scancode ? read_sdl_layout( g_sdl.m_key_from_scancode ) : sdl_layout_t{ };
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

	// SDL sets the cursor again itself.
	void keep_window_cursor( void* const* ) noexcept {
	}

	// SDL's event filter isn't part of the window: a video mode change
	// leaves it in place.
	void suspend_window_input( ) noexcept {
	}

	void resume_window_input( ) noexcept {
	}

	bool set_window_icon( void* window ) noexcept {
		if( !window || !load_sdl( ) )
			return false;

		if( !g_sdl.m_create_surface_from || !g_sdl.m_set_window_icon || !g_sdl.m_free_surface )
			return false;

		// SDL copies the pixels into the window's icon, so the surface over
		// the embedded bytes is freed at once. the masks read the bytes as
		// R, G, B, A in memory (little-endian).
		void* surface = g_sdl.m_create_surface_from( const_cast< std::uint8_t* >( app_icon_rgba ), app_icon_size,
		                                             app_icon_size, 32, app_icon_size * 4, 0x000000ffu, 0x0000ff00u,
		                                             0x00ff0000u, 0xff000000u );
		if( !surface )
			return false;

		g_sdl.m_set_window_icon( window, surface );
		g_sdl.m_free_surface( surface );

		return true;
	}

	bool post_test_key( void* window, char key, key_post_t post ) noexcept {
		if( !window || !postable_key( key ) || !load_sdl( ) || !g_sdl.m_push_event )
			return false;

		const std::uint32_t id = g_sdl.m_get_window_id( window );
		if( !id )
			return false;

		if( key == mouse4_character ) {
			const bool pressed = post == key_post_t::release || push_mouse4( id, true );
			return pressed && ( post == key_post_t::press || push_mouse4( id, false ) );
		}

		if( post != key_post_t::release ) {
			if( !push_key( id, key, true ) || ( key >= 'a' && !push_text( id, key ) ) )
				return false;
		}

		return post == key_post_t::press || push_key( id, key, false );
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
