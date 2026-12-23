// ui_sandbox: runs the client's UI in a plain window with fake data, so
// screens and HUD elements can be built without the game. It hosts the same
// UiBackend and D3D9 render interface the game uses, on the system's D3D9
// instead of DXVK.
//
//   ui_sandbox [document.rml] [--hud [coop | coop-splits | coop-done | coop-long | long | cm | fullgame | practice |
//   demo | nobar | clean | leave | leave-clean | maps | present] | --settings [section] | --menu] [--width W] [--height
//   H] [--hidden] [--screenshot out.png] [--wait seconds]
//
// --hidden never shows the window (--screenshot and --record imply it); --screenshot saves the back buffer, as a
// PNG for a name ending in .png and a BMP otherwise, after half a second, or
// --wait seconds, and exits. Without a document
// it opens the UI test document (ui/test/test.rml next to the executable). --settings opens the
// settings screen over a fake config (sample_settings.cpp) instead; --menu
// the main menu over a sample store (sample_menu.cpp). With --settings,
// --scaling smooth|point runs the real Crosshair feature over its rows, so the
// preview under the heading shows with that Scaling (#1490);
// --in-map shows it as while a map is loaded, the Crosshair section locked
// (#1012); --switch <page> opens a Settings page (-1 the list) two frames before
// --screenshot, and --probe <screen> <action> (repeatable) runs the UI probe,
// e.g. --probe settings "type 1 -0.5" types into the first number field (0 is
// the search). --mid dropdown|toast|hover X Y|close|section NAME|menu NAME|keys LIST opens
// --settings' or --options' first dropdown, adds a toast, moves the mouse to
// X Y, closes Settings, opens one of its sections, right-clicks a setting's
// row (its menu opens, 0.3 s before, settled) or presses keys (LIST:
// up,down,left,right,home,end,pageup,pagedown,delete,enter,escape,space,f2,s,m) about
// 0.05 s before --screenshot, so the picture shows the transition on its way
// (#331). --mid practice presses --session's Switch to Practice 1 s
// before it, once its sections have faded in (#1219). --toasts [one | long | stack] shows toasts from the start, over
// any screen or HUD: a one-line one, a two-line one, or (the default) a stack of three with the two-line one in the
// middle, which --mid toast pushes a
// fourth onto.
//
// --record <folder> [--frames N] [--fps F] [--warmup N] [--timeline file]
// renders N frames (600) in one run, each 1/F s (1/60) on from the last for
// the samples and the UI's own clock alike, and saves them as
// <folder>/00000.bmp on, after N warm-up frames (30) that aren't saved;
// --timeline plays scripted input over them (timeline.h), with a drawn
// cursor where it moves the pointer. --frame-times prints what each saved
// frame cost (the screens' events, the UI's update and draw) in ms, so a
// timeline that types shows what each key costs (#910).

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
}

int main( int count, char** arguments ) {
	using namespace p2sr;
	const sandbox::options_t options = sandbox::parse( count, arguments );
	if( int exit_code; sandbox::exit_for_usage( options, exit_code ) )
		return exit_code;
	sandbox::Sandbox sandbox( options );

	WNDCLASSW window_class{ };
	window_class.lpfnWndProc   = window_procedure;
	window_class.hInstance     = GetModuleHandleW( nullptr );
	window_class.hCursor       = LoadCursorW( nullptr, MAKEINTRESOURCEW( 32512 ) );
	window_class.lpszClassName = L"p2sr_ui_sandbox";
	RegisterClassW( &window_class );

	// --hidden (every capture): a frameless tool window far off every screen
	// that can't be activated and is never shown, so a capture never appears
	// on the user's desktop or takes their focus, mouse or keys (#1387).
	const DWORD style    = options.m_hidden ? WS_POPUP : WS_OVERLAPPEDWINDOW;
	const DWORD extended = options.m_hidden ? WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE : 0;
	const int   position = options.m_hidden ? -32000 : CW_USEDEFAULT;
	RECT        frame{ 0, 0, options.m_width, options.m_height };
	AdjustWindowRectEx( &frame, style, FALSE, extended );
	const HWND window = CreateWindowExW( extended, L"p2sr_ui_sandbox", L"P2SR UI sandbox", style, position, position,
	                                     frame.right - frame.left, frame.bottom - frame.top, nullptr, nullptr,
	                                     window_class.hInstance, nullptr );
	if( !window )
		return 1;

	// the system's D3D9, loaded at run time so nothing links d3d9.lib.
	void*       d3d9     = os::load_library( "d3d9.dll" );
	const auto  create   = reinterpret_cast< direct3d_create_fn_t >( os::library_symbol( d3d9, "Direct3DCreate9" ) );
	IDirect3D9* direct3d = create ? create( D3D_SDK_VERSION ) : nullptr;
	if( !direct3d ) {
		std::printf( "no D3D9 on this system\n" );
		return 1;
	}

	D3DPRESENT_PARAMETERS parameters{ };
	parameters.Windowed             = TRUE;
	parameters.SwapEffect           = D3DSWAPEFFECT_DISCARD;
	parameters.BackBufferFormat     = D3DFMT_X8R8G8B8;
	parameters.BackBufferWidth      = static_cast< UINT >( options.m_width );
	parameters.BackBufferHeight     = static_cast< UINT >( options.m_height );
	parameters.hDeviceWindow        = window;
	parameters.PresentationInterval = D3DPRESENT_INTERVAL_ONE;
	IDirect3DDevice9* device{ };
	const HRESULT     created = direct3d->CreateDevice( D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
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

	if( !sandbox.start( device, window ) )
		return 1;

	if( !options.m_hidden )
		ShowWindow( window, SW_SHOWNORMAL );

	while( !g_quit ) {
		MSG message{ };
		while( PeekMessageW( &message, nullptr, 0, 0, PM_REMOVE ) ) {
			TranslateMessage( &message );
			DispatchMessageW( &message );
		}

		if( g_resized ) {
			g_resized = false;
			RECT client{ };
			GetClientRect( window, &client );
			sandbox.resize( parameters, client.right, client.bottom );
		}

		if( !sandbox.frame( parameters ) )
			g_quit = true;
	}

	sandbox.stop( );
	device->Release( );
	direct3d->Release( );
	DestroyWindow( window );

	return 0;
}
