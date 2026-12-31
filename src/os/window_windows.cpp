#include "window.h"

#include "app_icon.h"

#include <Windows.h>
#include <windowsx.h>

#include <atomic>

namespace p2sr::os {
	namespace {
		// one subscription: the game has one window.
		HWND                      g_window{ };
		std::atomic< WNDPROC >    g_previous{ };
		std::atomic< input_fn_t > g_listener{ };
		std::atomic< void* >      g_context{ };
		bool                      g_suspended{ };  // out of the chain until resume

		// the mouse buttons the game holds, as MK_ flags.
		WPARAM g_game_buttons{ };

		// where the game has the cursor it wants (keep_window_cursor).
		std::atomic< void* const* > g_cursor{ };

		std::uint32_t modifiers( ) noexcept {
			std::uint32_t bits{ };

			if( GetKeyState( VK_CONTROL ) & 0x8000 )
				bits |= modifier_control;

			if( GetKeyState( VK_SHIFT ) & 0x8000 )
				bits |= modifier_shift;

			if( GetKeyState( VK_MENU ) & 0x8000 )
				bits |= modifier_alt;

			return bits;
		}

		// the keys there are two of, by which one a message is about: WM_KEYDOWN's lparam.
		key_t translate_pair( WPARAM key, LPARAM lparam ) noexcept {
			const bool extended = ( HIWORD( lparam ) & KF_EXTENDED ) != 0;
			const UINT scan     = LOBYTE( HIWORD( lparam ) );

			switch( key ) {
			case VK_SHIFT:
				return MapVirtualKeyA( scan, MAPVK_VSC_TO_VK_EX ) == VK_RSHIFT ? key_t::right_shift : key_t::shift;
			case VK_CONTROL:
				return extended ? key_t::right_control : key_t::control;
			case VK_MENU:
				return extended ? key_t::right_alt : key_t::alt;
			case VK_RETURN:
				return extended ? key_t::numpad_enter : key_t::enter;
			default:
				return key_t::unknown;
			}
		}

		// the keys that type a sign, the number pad's and the locks.
		key_t translate_sign( WPARAM key ) noexcept {
			switch( key ) {
			case VK_OEM_MINUS:
				return key_t::minus;
			case VK_OEM_PLUS:
				return key_t::equals;
			case VK_OEM_4:
				return key_t::left_bracket;
			case VK_OEM_6:
				return key_t::right_bracket;
			case VK_OEM_5:
				return key_t::backslash;
			case VK_OEM_1:
				return key_t::semicolon;
			case VK_OEM_7:
				return key_t::apostrophe;
			case VK_OEM_COMMA:
				return key_t::comma;
			case VK_OEM_PERIOD:
				return key_t::period;
			case VK_OEM_2:
				return key_t::slash;
			case VK_DECIMAL:
				return key_t::numpad_decimal;
			case VK_ADD:
				return key_t::numpad_add;
			case VK_SUBTRACT:
				return key_t::numpad_subtract;
			case VK_MULTIPLY:
				return key_t::numpad_multiply;
			case VK_DIVIDE:
				return key_t::numpad_divide;
			case VK_LWIN:
				return key_t::left_windows;
			case VK_RWIN:
				return key_t::right_windows;
			case VK_APPS:
				return key_t::menu;
			case VK_CAPITAL:
				return key_t::caps_lock;
			case VK_NUMLOCK:
				return key_t::num_lock;
			case VK_SCROLL:
				return key_t::scroll_lock;
			case VK_PAUSE:
				return key_t::pause;
			default:
				return key_t::unknown;
			}
		}

		key_t translate_key( WPARAM key, LPARAM lparam ) noexcept {
			if( key >= 'A' && key <= 'Z' )
				return static_cast< key_t >( static_cast< int >( key_t::a ) + static_cast< int >( key - 'A' ) );

			if( key >= '0' && key <= '9' )
				return static_cast< key_t >( static_cast< int >( key_t::digit_0 ) + static_cast< int >( key - '0' ) );

			if( key >= VK_F1 && key <= VK_F12 )
				return static_cast< key_t >( static_cast< int >( key_t::f1 ) + static_cast< int >( key - VK_F1 ) );

			if( key >= VK_NUMPAD0 && key <= VK_NUMPAD9 )
				return static_cast< key_t >( static_cast< int >( key_t::numpad_0 ) +
				                             static_cast< int >( key - VK_NUMPAD0 ) );

			switch( key ) {
			case VK_UP:
				return key_t::up;
			case VK_DOWN:
				return key_t::down;
			case VK_LEFT:
				return key_t::left;
			case VK_RIGHT:
				return key_t::right;
			case VK_HOME:
				return key_t::home;
			case VK_END:
				return key_t::end;
			case VK_PRIOR:
				return key_t::page_up;
			case VK_NEXT:
				return key_t::page_down;
			case VK_INSERT:
				return key_t::insert;
			case VK_DELETE:
				return key_t::delete_key;
			case VK_BACK:
				return key_t::backspace;
			case VK_TAB:
				return key_t::tab;
			case VK_ESCAPE:
				return key_t::escape;
			case VK_SPACE:
				return key_t::space;
			case VK_SHIFT:
			case VK_CONTROL:
			case VK_MENU:
			case VK_RETURN:
				return translate_pair( key, lparam );
			case VK_OEM_3:
				return key_t::grave;
			default:
				return translate_sign( key );
			}
		}

		// the button a press or release is about: 0 left, 1 right, 2 middle.
		std::int32_t button_of( UINT message ) noexcept {
			switch( message ) {
			case WM_LBUTTONDOWN:
			case WM_LBUTTONDBLCLK:
			case WM_LBUTTONUP:
				return 0;
			case WM_RBUTTONDOWN:
			case WM_RBUTTONDBLCLK:
			case WM_RBUTTONUP:
				return 1;
			default:
				return 2;
			}
		}

		// fill an event from a message; false for messages the UI ignores.
		bool translate( UINT message, WPARAM wparam, LPARAM lparam, input_event_t& event ) noexcept {
			event             = { };
			event.m_modifiers = modifiers( );

			switch( message ) {
			case WM_MOUSEMOVE:
				event.m_kind = input_kind_t::mouse_move;
				event.m_x    = GET_X_LPARAM( lparam );
				event.m_y    = GET_Y_LPARAM( lparam );

				return true;
			case WM_LBUTTONDOWN:
			case WM_RBUTTONDOWN:
			case WM_MBUTTONDOWN:
			case WM_LBUTTONDBLCLK:
			case WM_RBUTTONDBLCLK:
			case WM_MBUTTONDBLCLK:
				event.m_kind   = input_kind_t::mouse_down;
				event.m_button = button_of( message );
				event.m_x      = GET_X_LPARAM( lparam );
				event.m_y      = GET_Y_LPARAM( lparam );

				return true;
			case WM_LBUTTONUP:
			case WM_RBUTTONUP:
			case WM_MBUTTONUP:
				event.m_kind   = input_kind_t::mouse_up;
				event.m_button = button_of( message );
				event.m_x      = GET_X_LPARAM( lparam );
				event.m_y      = GET_Y_LPARAM( lparam );

				return true;
			case WM_XBUTTONDOWN:
			case WM_XBUTTONDBLCLK:
			case WM_XBUTTONUP:
				// the side buttons: Mouse 4 and Mouse 5.
				event.m_kind   = message == WM_XBUTTONUP ? input_kind_t::mouse_up : input_kind_t::mouse_down;
				event.m_button = GET_XBUTTON_WPARAM( wparam ) == XBUTTON2 ? 4 : 3;
				event.m_x      = GET_X_LPARAM( lparam );
				event.m_y      = GET_Y_LPARAM( lparam );

				return true;
			case WM_MOUSEWHEEL:
				event.m_kind  = input_kind_t::mouse_wheel;
				event.m_wheel = static_cast< float >( GET_WHEEL_DELTA_WPARAM( wparam ) ) / WHEEL_DELTA;

				return true;
			case WM_KEYDOWN:
			case WM_SYSKEYDOWN:
				event.m_kind = input_kind_t::key_down;
				event.m_key  = translate_key( wparam, lparam );

				return true;
			case WM_KEYUP:
			case WM_SYSKEYUP:
				event.m_kind = input_kind_t::key_up;
				event.m_key  = translate_key( wparam, lparam );

				return true;
			case WM_CHAR:
				// control characters (backspace, enter, escape) arrive as keys.
				if( wparam < 0x20 || wparam == 0x7F )
					return false;

				event.m_kind      = input_kind_t::text;
				event.m_character = static_cast< std::uint32_t >( wparam );

				return true;
			case WM_KILLFOCUS:
			case WM_ACTIVATEAPP:
				if( message == WM_ACTIVATEAPP && wparam )
					return false;

				event.m_kind = input_kind_t::focus_lost;
				return true;
			default:
				return false;
			}
		}

		constexpr WPARAM every_button{ MK_LBUTTON | MK_RBUTTON | MK_MBUTTON | MK_XBUTTON1 | MK_XBUTTON2 };

		// the MK_ flag of the button that a press or release is about.
		WPARAM button_flag( const input_event_t& event ) noexcept {
			constexpr WPARAM flags[]{ MK_LBUTTON, MK_RBUTTON, MK_MBUTTON, MK_XBUTTON1, MK_XBUTTON2 };

			return flags[ event.m_button ];
		}

		// whether a mouse button that the game holds comes up. it has to hear of that: it drops the next press of a button
		// that it still holds.
		bool game_button_up( const input_event_t& event ) noexcept {
			return event.m_kind == input_kind_t::mouse_up && ( g_game_buttons & button_flag( event ) ) != 0;
		}

		// a mouse message goes to the game. it names every button that is held, and the game takes one it doesn't know for a
		// press. but Windows also names those that went down on a screen, and some that are up again
		// (docs/re/raw_mouse.md, "A button's release"): only its own message presses a button.
		WPARAM pass_buttons( const input_event_t& event, WPARAM wparam ) noexcept {
			if( event.m_kind == input_kind_t::mouse_down )
				g_game_buttons |= button_flag( event );

			g_game_buttons &= wparam;

			return ( wparam & ~every_button ) | g_game_buttons;
		}

		LRESULT CALLBACK window_procedure( HWND window, UINT message, WPARAM wparam, LPARAM lparam ) {
			// Windows asks for a cursor: the game's (keep_window_cursor).
			void* const* const cursor = g_cursor.load( std::memory_order_relaxed );
			if( message == WM_SETCURSOR && LOWORD( lparam ) == HTCLIENT && cursor ) {
				SetCursor( static_cast< HCURSOR >( *cursor ) );
				return TRUE;
			}

			// what the listener takes stops here, but for the few the game always gets.
			const input_fn_t listener = g_listener.load( std::memory_order_acquire );
			input_event_t    event;

			if( listener && translate( message, wparam, lparam, event ) ) {
				const bool taken   = listener( g_context.load( std::memory_order_relaxed ), event );
				const bool reaches = always_reaches_game( event.m_kind ) || game_button_up( event );
				if( taken && !reaches )
					return 0;

				if( message >= WM_MOUSEFIRST && message <= WM_MOUSELAST )
					wparam = pass_buttons( event, wparam );
				else if( event.m_kind == input_kind_t::focus_lost )
					g_game_buttons = 0;  // the game lets go of everything too
			}

			return CallWindowProcW( g_previous.load( std::memory_order_acquire ), window, message, wparam, lparam );
		}

		bool first( HWND window ) noexcept {
			return IsWindow( window ) &&
			       GetWindowLongPtrW( window, GWLP_WNDPROC ) == reinterpret_cast< LONG_PTR >( &window_procedure );
		}

		// put ours first in the window's chain. the handler below is published before
		// ours goes in, so a message in between finds it.
		bool install( HWND window ) noexcept {
			g_previous.store( reinterpret_cast< WNDPROC >( GetWindowLongPtrW( window, GWLP_WNDPROC ) ),
			                  std::memory_order_release );
			SetLastError( 0 );

			const LONG_PTR previous = SetWindowLongPtrW( window, GWLP_WNDPROC,
			                                             reinterpret_cast< LONG_PTR >( &window_procedure ) );
			if( !previous && GetLastError( ) != 0 )
				return false;

			g_previous.store( reinterpret_cast< WNDPROC >( previous ), std::memory_order_release );
			return true;
		}

		// a mouse button's message says which one it is, and all that are held after it. a mouse move follows the release and
		// names the button still, as Windows does when the mouse thread took the release (docs/re/raw_mouse.md).
		bool post_mouse4( HWND window, key_post_t post ) noexcept {
			constexpr WPARAM down = MAKEWPARAM( MK_XBUTTON1, XBUTTON1 );
			constexpr WPARAM up   = MAKEWPARAM( 0, XBUTTON1 );

			if( post != key_post_t::release && !PostMessageW( window, WM_XBUTTONDOWN, down, 0 ) )
				return false;

			if( post == key_post_t::press )
				return true;

			return PostMessageW( window, WM_XBUTTONUP, up, 0 ) && PostMessageW( window, WM_MOUSEMOVE, MK_XBUTTON1, 0 );
		}

		// the embedded pixels as a 32-bit bitmap with alpha; null when it can't be made.
		HBITMAP make_icon_colours( ) noexcept {
			BITMAPV5HEADER header{ };
			header.bV5Size        = sizeof( header );
			header.bV5Width       = app_icon_size;
			header.bV5Height      = -app_icon_size;  // top-down rows
			header.bV5Planes      = 1;
			header.bV5BitCount    = 32;
			header.bV5Compression = BI_BITFIELDS;
			header.bV5RedMask     = 0x00ff0000;
			header.bV5GreenMask   = 0x0000ff00;
			header.bV5BlueMask    = 0x000000ff;
			header.bV5AlphaMask   = 0xff000000;

			void*         pixels{ };
			const HDC     screen  = GetDC( nullptr );
			const HBITMAP colours = CreateDIBSection( screen, reinterpret_cast< const BITMAPINFO* >( &header ),
			                                          DIB_RGB_COLORS, &pixels, nullptr, 0 );
			ReleaseDC( nullptr, screen );

			if( !colours )
				return nullptr;

			// RGBA to BGRA.
			auto* out = static_cast< std::uint8_t* >( pixels );

			for( int i = 0; i < app_icon_size * app_icon_size; ++i ) {
				out[ i * 4 + 0 ] = app_icon_rgba[ i * 4 + 2 ];
				out[ i * 4 + 1 ] = app_icon_rgba[ i * 4 + 1 ];
				out[ i * 4 + 2 ] = app_icon_rgba[ i * 4 + 0 ];
				out[ i * 4 + 3 ] = app_icon_rgba[ i * 4 + 3 ];
			}

			return colours;
		}

		HICON make_app_icon( ) noexcept {
			const HBITMAP colours = make_icon_colours( );
			if( !colours )
				return nullptr;

			const HBITMAP mask = CreateBitmap( app_icon_size, app_icon_size, 1, 1, nullptr );
			if( !mask ) {
				DeleteObject( colours );
				return nullptr;
			}

			ICONINFO    info{ TRUE, 0, 0, mask, colours };
			const HICON icon = CreateIconIndirect( &info );
			DeleteObject( colours );
			DeleteObject( mask );

			return icon;
		}
	}

	bool subscribe_window_input( void* window, input_fn_t listener, void* context ) noexcept {
		const HWND handle = static_cast< HWND >( window );
		if( !handle || !listener || !IsWindow( handle ) || g_window )
			return false;

		g_context.store( context, std::memory_order_relaxed );
		g_listener.store( listener, std::memory_order_release );

		if( !install( handle ) ) {
			g_listener.store( nullptr, std::memory_order_release );
			return false;
		}

		g_window       = handle;
		g_suspended    = false;
		g_game_buttons = 0;

		return true;
	}

	void unsubscribe_window_input( ) noexcept {
		if( !g_window )
			return;

		g_listener.store( nullptr, std::memory_order_release );

		// restore only when we are still first; otherwise a later subclass
		// chains through us, and ours stays as a pass-through.
		if( !g_suspended && first( g_window ) )
			SetWindowLongPtrW( g_window, GWLP_WNDPROC,
			                   reinterpret_cast< LONG_PTR >( g_previous.load( std::memory_order_acquire ) ) );

		g_window    = nullptr;
		g_suspended = false;
	}

	void keep_window_cursor( void* const* cursor ) noexcept {
		g_cursor.store( cursor, std::memory_order_relaxed );
	}

	void suspend_window_input( ) noexcept {
		// not first: whatever is above us chains through ours, which can't
		// leave without breaking that chain, so it stays.
		if( !g_window || g_suspended || !first( g_window ) )
			return;

		SetWindowLongPtrW( g_window, GWLP_WNDPROC,
		                   reinterpret_cast< LONG_PTR >( g_previous.load( std::memory_order_acquire ) ) );
		g_suspended = true;
	}

	void resume_window_input( ) noexcept {
		if( !g_window || !g_suspended )
			return;

		g_suspended = false;

		// the window is gone or refused: the UI gets no input, the game all of it.
		if( !IsWindow( g_window ) || !install( g_window ) ) {
			g_listener.store( nullptr, std::memory_order_release );
			g_window = nullptr;
		}
	}

	bool set_window_icon( void* window ) noexcept {
		if( !window || !IsWindow( static_cast< HWND >( window ) ) )
			return false;

		// made once; the window keeps using it for the process's life, so it is never
		// destroyed.
		static const HICON icon = make_app_icon( );
		if( !icon )
			return false;

		SendMessageW( static_cast< HWND >( window ), WM_SETICON, ICON_BIG, reinterpret_cast< LPARAM >( icon ) );
		SendMessageW( static_cast< HWND >( window ), WM_SETICON, ICON_SMALL, reinterpret_cast< LPARAM >( icon ) );

		return true;
	}

	bool post_test_key( void* window, char character, key_post_t post ) noexcept {
		if( !window || !postable_key( character ) )
			return false;

		if( character == mouse4_character )
			return post_mouse4( static_cast< HWND >( window ), post );

		// the virtual key of a letter is its capital; lParam holds a repeat
		// count of 1 and the scan code, and a release sets bits 30 and 31.
		const bool   letter = character >= 'a';
		const WPARAM key    = static_cast< WPARAM >( letter ? character - 'a' + 'A' : character );
		const UINT   scan   = MapVirtualKeyW( static_cast< UINT >( key ), MAPVK_VK_TO_VSC );
		const LPARAM down   = 1 | static_cast< LPARAM >( scan << 16 );
		const LPARAM up     = down | static_cast< LPARAM >( 0xC0000000u );

		const HWND handle = static_cast< HWND >( window );
		if( post != key_post_t::release && !PostMessageW( handle, WM_KEYDOWN, key, down ) )
			return false;

		return post == key_post_t::press || PostMessageW( handle, WM_KEYUP, key, up );
	}

	// where the game puts its window is left alone here.
	void keep_window_place( void* ) noexcept {
	}

	bool window_client_size( void* window, std::int32_t& width, std::int32_t& height ) noexcept {
		RECT rect{ };
		if( !window || !GetClientRect( static_cast< HWND >( window ), &rect ) )
			return false;

		width  = rect.right - rect.left;
		height = rect.bottom - rect.top;

		return true;
	}
}
