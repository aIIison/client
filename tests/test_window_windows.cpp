#include "tests.h"
#include "window.h"

#include <Windows.h>

// what the game's window hears of the mouse while a screen of the client's takes it.
namespace p2sr::tests {
	namespace {
		// the last mouse message that reached the window, as the game would see it.
		UINT   g_message{ };
		WPARAM g_wparam{ };

		LRESULT CALLBACK game_procedure( HWND window, UINT message, WPARAM wparam, LPARAM lparam ) {
			if( message >= WM_MOUSEFIRST && message <= WM_MOUSELAST ) {
				g_message = message;
				g_wparam  = wparam;
			}

			return DefWindowProcW( window, message, wparam, lparam );
		}

		// a screen is open: it takes everything.
		bool screen_takes( void* context, const os::input_event_t& ) {
			return *static_cast< const bool* >( context );
		}

		// a window that never shows, whose input goes through ours first.
		class GameWindow {
		public:
			GameWindow( ) {
				WNDCLASSEXW window{ };
				window.cbSize        = sizeof( window );
				window.lpfnWndProc   = &game_procedure;
				window.hInstance     = GetModuleHandleW( nullptr );
				window.lpszClassName = L"p2sr_test_window";
				RegisterClassExW( &window );

				m_window = CreateWindowExW( 0, window.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
				                            window.hInstance, nullptr );
				m_heard  = os::subscribe_window_input( m_window, &screen_takes, &m_screen );
			}

			~GameWindow( ) {
				os::unsubscribe_window_input( );
				DestroyWindow( m_window );
			}

			GameWindow( const GameWindow& )            = delete;
			GameWindow& operator=( const GameWindow& ) = delete;

			// whether the message reaches the game, naming these buttons.
			bool gets( UINT message, WPARAM wparam, WPARAM expected ) {
				return sends( message, wparam ) && g_wparam == expected;
			}

			bool sends( UINT message, WPARAM wparam ) {
				g_message = 0;
				SendMessageW( m_window, message, wparam, 0 );

				return g_message == message;
			}

			bool m_heard{ };
			bool m_screen{ };

		private:
			HWND m_window{ };
		};

		// a button pressed in the game and let go over a screen comes up for the game. what is clicked on the screen
		// meanwhile stays there, also as a button that the other one's message names.
		bool test_release_over_a_screen( ) {
			constexpr WPARAM side = MAKEWPARAM( 0, XBUTTON1 );

			GameWindow game;
			if( !game.m_heard || !game.gets( WM_XBUTTONDOWN, side | MK_XBUTTON1, side | MK_XBUTTON1 ) )
				return false;

			game.m_screen = true;

			if( game.sends( WM_LBUTTONDOWN, MK_XBUTTON1 | MK_LBUTTON ) || !game.gets( WM_XBUTTONUP, side | MK_LBUTTON, side ) )
				return false;

			if( game.sends( WM_LBUTTONUP, 0 ) || game.sends( WM_XBUTTONDOWN, side | MK_XBUTTON1 ) ||
			    game.sends( WM_XBUTTONUP, side ) )
				return false;

			// the next press in the game is one.
			game.m_screen = false;
			return game.gets( WM_XBUTTONDOWN, side | MK_XBUTTON1, side | MK_XBUTTON1 );
		}

		// Windows can go on naming a button that is up: only the button's own message is a press for the game.
		bool test_move_is_no_press( ) {
			constexpr WPARAM side = MAKEWPARAM( 0, XBUTTON1 );

			GameWindow game;
			if( !game.m_heard || !game.gets( WM_MOUSEMOVE, MK_XBUTTON1 | MK_SHIFT, MK_SHIFT ) )
				return false;

			// held, it stays held, also when another button goes down.
			if( !game.gets( WM_XBUTTONDOWN, side | MK_XBUTTON1, side | MK_XBUTTON1 ) ||
			    !game.gets( WM_MOUSEMOVE, MK_XBUTTON1, MK_XBUTTON1 ) ||
			    !game.gets( WM_LBUTTONDOWN, MK_XBUTTON1 | MK_LBUTTON, MK_XBUTTON1 | MK_LBUTTON ) )
				return false;

			// up, no other message brings it back.
			if( !game.gets( WM_XBUTTONUP, side | MK_LBUTTON, side | MK_LBUTTON ) ||
			    !game.gets( WM_MOUSEMOVE, MK_XBUTTON1 | MK_LBUTTON, MK_LBUTTON ) ||
			    !game.gets( WM_LBUTTONUP, MK_XBUTTON1, 0 ) )
				return false;

			// and the game lets go of everything when it loses the focus.
			game.sends( WM_XBUTTONDOWN, side | MK_XBUTTON1 );
			game.sends( WM_KILLFOCUS, 0 );
			return game.gets( WM_MOUSEMOVE, MK_XBUTTON1, 0 );
		}

		constexpr test_t tests[]{
		    { "window_release_over_a_screen", &test_release_over_a_screen },
		    { "window_move_is_no_press", &test_move_is_no_press },
		};
	}

	const add_tests_t add{ tests };
}
