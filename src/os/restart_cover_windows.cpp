#include "restart_cover.h"

#include "restart_cover_picture.h"
#include "text_windows.h"

#include <Windows.h>

#include <cwchar>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>

namespace p2sr::os {
	namespace {
		// the old game's window and picture, for the new process only.
		constexpr const wchar_t* cover_variable = L"P2SR_RESTART_COVER";
		constexpr const wchar_t* cover_class    = L"P2SRRestartCover";

		// the bar: hand over (the result is percent * 1000) and stop; close.
		constexpr UINT message_percent = WM_APP + 1;
		constexpr UINT message_close   = WM_APP + 2;

		// the first top-level window of one process with that class.
		struct window_search_t {
			DWORD          m_process;
			const wchar_t* m_class;
			bool           m_visible;  // only one that is on screen
			HWND           m_found;
		};

		BOOL CALLBACK check_window( HWND window, LPARAM context ) {
			auto& search = *reinterpret_cast< window_search_t* >( context );

			DWORD process{ };
			GetWindowThreadProcessId( window, &process );

			if( process != search.m_process || ( search.m_visible && !IsWindowVisible( window ) ) )
				return TRUE;

			wchar_t name[ 32 ]{ };

			if( !GetClassNameW( window, name, 32 ) || std::wcscmp( name, search.m_class ) != 0 )
				return TRUE;

			search.m_found = window;
			return FALSE;
		}

		// this process's game window, by the engine's window class.
		HWND game_window( ) {
			window_search_t search{ };
			search.m_process = GetCurrentProcessId( );
			search.m_class   = L"Valve001";
			search.m_visible = true;
			EnumWindows( &check_window, reinterpret_cast< LPARAM >( &search ) );

			return search.m_found;
		}

		// a process's cover window.
		HWND cover_window( DWORD process ) {
			window_search_t search{ };
			search.m_process = process;
			search.m_class   = cover_class;
			EnumWindows( &check_window, reinterpret_cast< LPARAM >( &search ) );

			return search.m_found;
		}

		RECT monitor_rect( HWND window ) {
			MONITORINFO info{ };
			info.cbSize = sizeof( info );
			GetMonitorInfoW( MonitorFromWindow( window, MONITOR_DEFAULTTONEAREST ), &info );

			return info.rcMonitor;
		}

		// the cover: its picture and what its window needs.
		struct cover_t : cover_picture_t {
			float     m_frozen{ -1.0f };
			ULONGLONG m_start{ };
			RECT      m_rect{ };
			bool      m_foreground{ };
			bool      m_fullscreen{ };
			HWND      m_above{ };  // the old game's window: the cover goes right above it
			HANDLE    m_shown{ };
		};

		cover_t* g_cover{ };

		float shown_percent( const cover_t& cover ) {
			if( cover.m_frozen >= 0.0f )
				return cover.m_frozen;

			const float seconds = static_cast< float >( GetTickCount64( ) - cover.m_start ) / 1000.0f;
			return cover_percent_after( cover.m_from, seconds );
		}

		void paint( HWND window, cover_t& cover ) {
			PAINTSTRUCT paint{ };
			const HDC   context = BeginPaint( window, &paint );
			RECT        client{ };
			GetClientRect( window, &client );
			compose_cover( cover, shown_percent( cover ) );

			// the picture as large as the window.
			BITMAPINFO info{ };
			info.bmiHeader.biSize        = sizeof( info.bmiHeader );
			info.bmiHeader.biWidth       = cover.m_width;
			info.bmiHeader.biHeight      = -cover.m_height;
			info.bmiHeader.biPlanes      = 1;
			info.bmiHeader.biBitCount    = 32;
			info.bmiHeader.biCompression = BI_RGB;
			SetStretchBltMode( context, HALFTONE );
			StretchDIBits( context, 0, 0, client.right, client.bottom, 0, 0, cover.m_width, cover.m_height,
			               cover.m_frame.data( ), &info, DIB_RGB_COLORS, SRCCOPY );
			EndPaint( window, &paint );
		}

		LRESULT CALLBACK cover_procedure( HWND window, UINT message, WPARAM wparam, LPARAM lparam ) {
			cover_t* cover = g_cover;

			switch( message ) {
			case WM_PAINT:
				if( cover ) {
					paint( window, *cover );
					return 0;
				}

				break;
			case WM_ERASEBKGND:
				return 1;
			case WM_TIMER:
				if( cover && GetTickCount64( ) - cover->m_start > cover_give_up_ms )
					DestroyWindow( window );
				else if( cover && cover->m_frozen < 0.0f )
					InvalidateRect( window, nullptr, FALSE );

				return 0;
			case WM_DISPLAYCHANGE:
				// an exclusive fullscreen game left its display mode: the
				// cover fills the monitor again.
				if( cover && cover->m_fullscreen ) {
					const RECT rect = monitor_rect( window );
					SetWindowPos( window, nullptr, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
					              SWP_NOZORDER | SWP_NOACTIVATE );
				}

				return 0;
			case WM_MOUSEACTIVATE:
				return MA_NOACTIVATE;
			case message_percent:
				if( !cover )
					return -1;

				cover->m_frozen = shown_percent( *cover );
				return static_cast< LRESULT >( cover->m_frozen * 1000.0f );
			case message_close:
				DestroyWindow( window );

				return 0;
			case WM_DESTROY:
				PostQuitMessage( 0 );

				return 0;
			default:
				break;
			}

			return DefWindowProcW( window, message, wparam, lparam );
		}

		// where the cover goes: right above the old game, under whatever was above it;
		// over everything while the game had the foreground.
		HWND place_of( const cover_t& cover ) {
			if( cover.m_foreground )
				return HWND_TOPMOST;

			if( !cover.m_above || !IsWindow( cover.m_above ) )
				return HWND_TOP;

			const HWND above = GetWindow( cover.m_above, GW_HWNDPREV );
			return above ? above : HWND_TOP;
		}

		DWORD WINAPI cover_thread( void* parameter ) {
			auto* cover = static_cast< cover_t* >( parameter );

			WNDCLASSEXW type{ };
			type.cbSize        = sizeof( type );
			type.lpfnWndProc   = &cover_procedure;
			type.hInstance     = GetModuleHandleW( nullptr );
			type.lpszClassName = cover_class;
			type.hCursor       = LoadCursorW( nullptr, MAKEINTRESOURCEW( 32512 ) );
			RegisterClassExW( &type );

			const RECT  rect   = cover->m_rect;
			const DWORD styles = WS_EX_TOOLWINDOW | ( cover->m_foreground ? WS_EX_TOPMOST : 0 );

			const HWND window = CreateWindowExW( styles, cover_class, L"P2SR Client", WS_POPUP, rect.left, rect.top,
			                                     rect.right - rect.left, rect.bottom - rect.top, nullptr, nullptr,
			                                     type.hInstance, nullptr );
			if( !window ) {
				SetEvent( cover->m_shown );
				return 0;
			}

			SetWindowPos( window, place_of( *cover ), 0, 0, 0, 0,
			              SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW );
			UpdateWindow( window );

			// the game hands the foreground to the cover, and the cover to the new game.
			if( cover->m_foreground )
				SetForegroundWindow( window );

			SetTimer( window, 1, cover_frame_ms, nullptr );
			SetEvent( cover->m_shown );

			MSG message{ };
			while( GetMessageW( &message, nullptr, 0, 0 ) > 0 ) {
				TranslateMessage( &message );
				DispatchMessageW( &message );
			}

			return 0;
		}

		// what name_restart_cover wrote, up to the picture's name after the '|'.
		constexpr const wchar_t* cover_format = L"%ld %ld %ld %ld %d %d %llu %lf";

		bool read_cover( const wchar_t* value, const std::string& picture, cover_t& cover ) {
			long               x{ }, y{ }, width{ }, height{ };
			int                foreground{ }, fullscreen{ };
			unsigned long long above{ };
			double             percent{ };

			const int read = swscanf_s( value, cover_format, &x, &y, &width, &height, &foreground, &fullscreen, &above,
			                            &percent );
			if( read != 8 || width <= 0 || height <= 0 || !read_cover_picture( picture, cover ) )
				return false;

			cover.m_rect       = { x, y, x + width, y + height };
			cover.m_foreground = foreground != 0;
			cover.m_fullscreen = fullscreen != 0;
			cover.m_above      = reinterpret_cast< HWND >( static_cast< std::uintptr_t >( above ) );
			cover.m_from       = static_cast< float >( percent );

			return true;
		}
	}

	void name_restart_cover( const std::string& picture, float percent ) {
		const HWND window = game_window( );
		RECT       client{ };
		if( !window || !GetClientRect( window, &client ) )
			return;

		POINT corner{ 0, 0 };
		ClientToScreen( window, &corner );

		// fullscreen: the client area is the whole monitor.
		const RECT monitor   = monitor_rect( window );
		const bool at_corner = corner.x == monitor.left && corner.y == monitor.top;
		const bool as_large  = client.right == monitor.right - monitor.left &&
		                      client.bottom == monitor.bottom - monitor.top;
		const bool fullscreen = at_corner && as_large;
		const bool foreground = GetForegroundWindow( ) == window;

		// read back by read_cover.
		wchar_t value[ 64 ];
		std::swprintf( value, sizeof( value ) / sizeof( value[ 0 ] ), L"%ld %ld %ld %ld %d %d %llu %.3f|", corner.x,
		               corner.y, client.right, client.bottom, foreground ? 1 : 0, fullscreen ? 1 : 0,
		               static_cast< unsigned long long >( reinterpret_cast< std::uintptr_t >( window ) ),
		               static_cast< double >( percent ) );
		SetEnvironmentVariableW( cover_variable, ( value + to_wide( picture ) ).c_str( ) );
	}

	void allow_restart_cover( std::uint32_t process ) {
		SetEnvironmentVariableW( cover_variable, nullptr );
		const HWND window = game_window( );
		if( process && window && GetForegroundWindow( ) == window )
			AllowSetForegroundWindow( process );
	}

	bool restart_cover_shown( std::uint32_t process ) {
		const HWND window = process ? cover_window( process ) : nullptr;
		return window && IsWindowVisible( window );
	}

	bool open_restart_cover( ) {
		wchar_t     value[ 1024 ]{ };
		const DWORD length = GetEnvironmentVariableW( cover_variable, value, 1024 );
		SetEnvironmentVariableW( cover_variable, nullptr );

		const wchar_t* bar = length && length < 1024 ? std::wcschr( value, L'|' ) : nullptr;
		if( !bar )
			return false;

		auto              cover   = std::make_unique< cover_t >( );
		const std::string picture = to_utf8( std::wstring{ bar + 1 } );
		const bool        read    = read_cover( value, picture, *cover );

		std::error_code error;
		std::filesystem::remove( std::filesystem::u8path( picture ), error );

		if( !read )
			return false;

		cover->m_bar   = find_cover_bar( *cover );
		cover->m_start = GetTickCount64( );
		cover->m_shown = CreateEventW( nullptr, TRUE, FALSE, nullptr );
		if( !cover->m_shown )
			return false;

		// the cover lives as long as this process: its thread ends with its
		// window, and the little it holds goes with the process.
		g_cover             = cover.release( );
		const HANDLE thread = CreateThread( nullptr, 0, &cover_thread, g_cover, 0, nullptr );
		if( !thread )
			return false;

		CloseHandle( thread );
		WaitForSingleObject( g_cover->m_shown, 1000 );

		return restart_cover_shown( GetCurrentProcessId( ) );
	}

	float restart_cover_percent( ) {
		const HWND window = cover_window( GetCurrentProcessId( ) );
		DWORD_PTR  result{ };
		if( !window || !SendMessageTimeoutW( window, message_percent, 0, 0, SMTO_ABORTIFHUNG, 500, &result ) ||
		    static_cast< LRESULT >( result ) < 0 )
			return -1.0f;

		return static_cast< float >( static_cast< LRESULT >( result ) ) / 1000.0f;
	}

	void close_restart_cover( ) {
		const HWND window = cover_window( GetCurrentProcessId( ) );
		DWORD_PTR  result{ };

		if( window )
			SendMessageTimeoutW( window, message_close, 0, 0, SMTO_ABORTIFHUNG, 500, &result );
	}
}
