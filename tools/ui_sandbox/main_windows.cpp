// ui_sandbox: the client's UI in a plain window with fake data, so screens and HUD elements can be built without the
// game (ui_sandbox --help lists its flags). same UiBackend and D3D9 render interface as in game, on the system's D3D9.

#include "os.h"
#include "sandbox_common.h"

#include <Windows.h>
#include <d3d9.h>

#include <cstdio>

namespace {

	using direct3d_create_fn_t = IDirect3D9*(WINAPI*)( UINT version );

	bool g_resized{ };
	bool g_quit{ };

	LRESULT CALLBACK window_procedure( HWND window, UINT message, WPARAM wparam, LPARAM lparam ) {
		// a resize and a close are picked up by run's loop.
		switch( message ) {
		case WM_SIZE:
			if( wparam != SIZE_MINIMIZED )
				g_resized = true;

			return 0;
		case WM_CLOSE:
			g_quit = true;

			return 0;
		default:
			return DefWindowProcW( window, message, wparam, lparam );
		}
	}

	// a plain window of the size asked for; null when it couldn't be made.
	HWND create_window( const p2sr::sandbox::options_t& options ) {
		WNDCLASSW window_class{ };
		window_class.lpfnWndProc   = window_procedure;
		window_class.hInstance     = GetModuleHandleW( nullptr );
		window_class.hCursor       = LoadCursorW( nullptr, MAKEINTRESOURCEW( 32512 ) );
		window_class.lpszClassName = L"p2sr_ui_sandbox";
		RegisterClassW( &window_class );

		// --hidden (every capture): a frameless tool window far off every screen
		// that can't be activated and is never shown, so a capture never appears
		// on the user's desktop or takes their focus, mouse or keys.
		const DWORD style    = options.m_hidden ? WS_POPUP : WS_OVERLAPPEDWINDOW;
		const DWORD extended = options.m_hidden ? WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE : 0;
		const int   position = options.m_hidden ? -32000 : CW_USEDEFAULT;
		RECT        frame{ 0, 0, options.m_width, options.m_height };
		AdjustWindowRectEx( &frame, style, FALSE, extended );

		return CreateWindowExW( extended, L"p2sr_ui_sandbox", L"P2SR UI sandbox", style, position, position,
		                        frame.right - frame.left, frame.bottom - frame.top, nullptr, nullptr,
		                        window_class.hInstance, nullptr );
	}

	// the system's D3D9, loaded at run time so nothing links d3d9.lib.
	IDirect3D9* create_direct3d( ) {
		void*      d3d9 = p2sr::os::load_library( "d3d9.dll" );
		const auto create =
		    reinterpret_cast< direct3d_create_fn_t >( p2sr::os::library_symbol( d3d9, "Direct3DCreate9" ) );

		return create ? create( D3D_SDK_VERSION ) : nullptr;
	}

	// presented at the screen's rate.
	D3DPRESENT_PARAMETERS present_parameters( HWND window, const p2sr::sandbox::options_t& options ) {
		D3DPRESENT_PARAMETERS parameters{ };
		parameters.Windowed             = TRUE;
		parameters.SwapEffect           = D3DSWAPEFFECT_DISCARD;
		parameters.BackBufferFormat     = D3DFMT_X8R8G8B8;
		parameters.BackBufferWidth      = static_cast< UINT >( options.m_width );
		parameters.BackBufferHeight     = static_cast< UINT >( options.m_height );
		parameters.hDeviceWindow        = window;
		parameters.PresentationInterval = options.steps( ) ? D3DPRESENT_INTERVAL_IMMEDIATE : D3DPRESENT_INTERVAL_ONE;

		return parameters;
	}

	// frames until the window closes.
	void run( p2sr::sandbox::Sandbox& sandbox, HWND window, D3DPRESENT_PARAMETERS& parameters ) {
		while( !g_quit ) {
			MSG message{ };

			while( PeekMessageW( &message, nullptr, 0, 0, PM_REMOVE ) ) {
				// handle what arrived since the last frame.
				TranslateMessage( &message );
				DispatchMessageW( &message );
			}

			// the device follows the window's size.
			if( g_resized ) {
				g_resized = false;
				RECT client{ };
				GetClientRect( window, &client );
				sandbox.resize( parameters, client.right, client.bottom );
			}

			// a frame that fails ends the run.
			if( !sandbox.frame( parameters ) )
				g_quit = true;
		}
	}
}

int main( int count, char** arguments ) {
	using namespace p2sr;

	// the command line; a mistake or --help ends here.
	const sandbox::options_t options = sandbox::parse( count, arguments );
	if( int exit_code; sandbox::exit_for_usage( options, exit_code ) )
		return exit_code;

	sandbox::Sandbox sandbox( options );

	const HWND window = create_window( options );

	if( !window )
		return 1;

	IDirect3D9* direct3d = create_direct3d( );

	if( !direct3d ) {
		std::printf( "no D3D9 on this system\n" );
		return 1;
	}

	D3DPRESENT_PARAMETERS parameters = present_parameters( window, options );
	IDirect3DDevice9*     device{ };

	const HRESULT created = direct3d->CreateDevice( D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
	                                                D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE,
	                                                &parameters, &device );

	if( FAILED( created ) ) {
		// a D3D9 device can't be made while another program (a game) holds
		// the display in exclusive fullscreen; try again once it doesn't.
		std::printf( created == D3DERR_DEVICELOST
		                 ? "couldn't create a D3D9 device: another program is in exclusive fullscreen\n"
		                 : "couldn't create a D3D9 device\n" );
		direct3d->Release( );

		return 1;
	}

	// start the UI, then run frames until the window closes.
	if( !sandbox.start( device, window ) )
		return 1;

	if( !options.m_hidden )
		ShowWindow( window, SW_SHOWNORMAL );

	run( sandbox, window, parameters );

	// release everything in the opposite order.
	sandbox.stop( );
	device->Release( );
	direct3d->Release( );
	DestroyWindow( window );

	return sandbox.jumps( ) == 0 ? 0 : 1;
}
