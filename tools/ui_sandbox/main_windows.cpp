// ui_sandbox: runs the client's UI in a plain window with fake data, so
// screens and HUD elements can be built without the game. It hosts the same
// UiBackend and D3D9 render interface the game uses, on the system's D3D9
// instead of DXVK.
//
//   ui_sandbox [document.rml] [--hud | --settings | --menu] [--width W] [--height H] [--hidden] [--screenshot out.bmp]
//
// --hidden never shows the window; --screenshot renders a few frames, saves
// the back buffer as a BMP and exits. Without a document it opens the UI test
// document (ui/test/test.rml next to the executable). --settings opens the
// settings screen over a fake config (sample_settings.cpp) instead; --menu
// the main menu over a sample store (sample_menu.cpp).

#include "config.h"
#include "sample_hud.h"
#include "sample_menu.h"
#include "sample_settings.h"
#include "settings/settings_screen.h"
#include "ui.h"
#include "ui_backend.h"
#include "version.h"

#include <Windows.h>
#include <d3d9.h>

#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

	// one row of the fake list 'sandbox.rows' (test/list.rml shows it).
	struct sandbox_row_t {
		char         m_name[ 32 ];
		std::int32_t m_value;
		bool         m_on;
	};
	using direct3d_create_fn_t = IDirect3D9*(WINAPI*)( UINT version );

	struct options_t {
		std::string  m_document;
		std::string  m_screenshot;
		std::int32_t m_width{ 1600 };
		std::int32_t m_height{ 900 };
		bool         m_hidden{ };
		bool         m_hud{ };
		bool         m_settings{ };
		bool         m_menu{ };
	};

	struct sandbox_t {
		IDirect3DDevice9*     m_device{ };
		D3DPRESENT_PARAMETERS m_parameters{ };
		bool                  m_resized{ };
		bool                  m_quit{ };
	};

	sandbox_t g_sandbox;

	std::string executable_folder( ) {
		char              path[ MAX_PATH ]{ };
		const DWORD       length = GetModuleFileNameA( nullptr, path, MAX_PATH );
		std::string       folder{ path, length };
		const std::size_t slash = folder.find_last_of( "\\/" );
		folder                  = slash == std::string::npos ? std::string{ "." } : folder.substr( 0, slash );
		for( char& character : folder ) {
			if( character == '\\' )
				character = '/';
		}

		return folder;
	}

	LRESULT CALLBACK window_procedure( HWND window, UINT message, WPARAM wparam, LPARAM lparam ) {
		switch( message ) {
		case WM_SIZE:
			if( wparam != SIZE_MINIMIZED )
				g_sandbox.m_resized = true;
			return 0;
		case WM_CLOSE:
			g_sandbox.m_quit = true;
			return 0;
		default:
			return DefWindowProcW( window, message, wparam, lparam );
		}
	}

	// the back buffer as a 32-bit BMP, top row first.
	bool save_screenshot( IDirect3DDevice9* device, const std::string& path ) {
		IDirect3DSurface9* back_buffer{ };
		if( FAILED( device->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, &back_buffer ) ) )
			return false;

		D3DSURFACE_DESC description{ };
		back_buffer->GetDesc( &description );
		IDirect3DSurface9* copy{ };
		bool               saved{ };
		if( SUCCEEDED( device->CreateOffscreenPlainSurface( description.Width, description.Height, description.Format, D3DPOOL_SYSTEMMEM, &copy, nullptr ) ) &&
		    SUCCEEDED( device->GetRenderTargetData( back_buffer, copy ) ) ) {
			D3DLOCKED_RECT locked{ };
			if( SUCCEEDED( copy->LockRect( &locked, nullptr, D3DLOCK_READONLY ) ) ) {
				const std::int32_t width  = static_cast< std::int32_t >( description.Width );
				const std::int32_t height = static_cast< std::int32_t >( description.Height );
				BITMAPFILEHEADER   file{ };
				BITMAPINFOHEADER   info{ };
				info.biSize        = sizeof( info );
				info.biWidth       = width;
				info.biHeight      = -height;
				info.biPlanes      = 1;
				info.biBitCount    = 32;
				info.biCompression = BI_RGB;
				file.bfType        = 0x4D42;
				file.bfOffBits     = sizeof( file ) + sizeof( info );
				file.bfSize        = file.bfOffBits + static_cast< DWORD >( width * height * 4 );
				if( FILE* out = std::fopen( path.c_str( ), "wb" ) ) {
					std::fwrite( &file, sizeof( file ), 1, out );
					std::fwrite( &info, sizeof( info ), 1, out );
					for( std::int32_t y = 0; y < height; ++y )
						std::fwrite( static_cast< const std::uint8_t* >( locked.pBits ) + static_cast< std::size_t >( y ) * locked.Pitch, 4, static_cast< std::size_t >( width ), out );
					std::fclose( out );
					saved = true;
				}
				copy->UnlockRect( );
			}
		}
		if( copy )
			copy->Release( );
		back_buffer->Release( );

		return saved;
	}

	options_t parse( int count, char** arguments ) {
		options_t options;
		for( int index = 1; index < count; ++index ) {
			const std::string argument = arguments[ index ];
			if( argument == "--hidden" )
				options.m_hidden = true;
			else if( argument == "--hud" )
				options.m_hud = true;
			else if( argument == "--settings" )
				options.m_settings = true;
			else if( argument == "--menu" )
				options.m_menu = true;
			else if( argument == "--screenshot" && index + 1 < count )
				options.m_screenshot = arguments[ ++index ];
			else if( argument == "--width" && index + 1 < count )
				options.m_width = std::atoi( arguments[ ++index ] );
			else if( argument == "--height" && index + 1 < count )
				options.m_height = std::atoi( arguments[ ++index ] );
			else
				options.m_document = argument;
		}

		return options;
	}
}

int main( int count, char** arguments ) {
	using namespace p2sr;
	const options_t   options  = parse( count, arguments );
	const std::string ui       = executable_folder( ) + "/ui";
	const std::string document = options.m_document.empty( ) ? std::string{ "test/test.rml" } : options.m_document;
	std::printf( "ui_sandbox %s: %s\n", version( ), document.c_str( ) );

	WNDCLASSW window_class{ };
	window_class.lpfnWndProc   = window_procedure;
	window_class.hInstance     = GetModuleHandleW( nullptr );
	window_class.hCursor       = LoadCursorW( nullptr, MAKEINTRESOURCEW( 32512 ) );
	window_class.lpszClassName = L"p2sr_ui_sandbox";
	RegisterClassW( &window_class );

	RECT frame{ 0, 0, options.m_width, options.m_height };
	AdjustWindowRect( &frame, WS_OVERLAPPEDWINDOW, FALSE );
	const HWND window = CreateWindowExW( 0, L"p2sr_ui_sandbox", L"P2SR UI sandbox", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, frame.right - frame.left, frame.bottom - frame.top, nullptr, nullptr, window_class.hInstance, nullptr );
	if( !window )
		return 1;

	// the system's D3D9, loaded at run time so nothing links d3d9.lib.
	const HMODULE d3d9     = LoadLibraryW( L"d3d9.dll" );
	const auto    create   = d3d9 ? reinterpret_cast< direct3d_create_fn_t >( GetProcAddress( d3d9, "Direct3DCreate9" ) ) : nullptr;
	IDirect3D9*   direct3d = create ? create( D3D_SDK_VERSION ) : nullptr;
	if( !direct3d ) {
		std::printf( "no D3D9 on this system\n" );
		return 1;
	}

	D3DPRESENT_PARAMETERS& parameters = g_sandbox.m_parameters;
	parameters.Windowed               = TRUE;
	parameters.SwapEffect             = D3DSWAPEFFECT_DISCARD;
	parameters.BackBufferFormat       = D3DFMT_X8R8G8B8;
	parameters.BackBufferWidth        = static_cast< UINT >( options.m_width );
	parameters.BackBufferHeight       = static_cast< UINT >( options.m_height );
	parameters.hDeviceWindow          = window;
	parameters.PresentationInterval   = D3DPRESENT_INTERVAL_ONE;
	if( FAILED( direct3d->CreateDevice( D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, &parameters, &g_sandbox.m_device ) ) ) {
		std::printf( "couldn't create a D3D9 device\n" );
		direct3d->Release( );
		return 1;
	}

	UiBackend& backend = UiBackend::instance( );
	UiBackend::set_log_sink( []( const char* line ) {
		std::fputs( line, stdout );
	} );
	if( !backend.attach( g_sandbox.m_device, options.m_hidden ? nullptr : window, ui.c_str( ) ) ) {
		std::printf( "RmlUi couldn't start\n" );
		return 1;
	}

	// fake data: a ticking timer any document can bind as {{ sandbox.time }}.
	Ui         host;
	char       time_text[ 16 ]{ "0.00" };
	int        frames{ };
	ui_model_t model = host.create_model( "sandbox" );
	host.bind_text( model, "time", time_text, sizeof( time_text ) );
	host.bind_integer( model, "frames", &frames );

	// fake list: name, value and a flag per row, for bind_list.
	sandbox_row_t     rows[]{ { "Portal Gun", 1, true }, { "Smooth Jazz", 2, false }, { "Cube Momentum", 3, true } };
	const std::size_t row_count = sizeof( rows ) / sizeof( rows[ 0 ] );
	const ui_field_t  row_fields[]{
        { "name", ui_value_t::text, offsetof( sandbox_row_t, m_name ), sizeof( sandbox_row_t::m_name ) },
        { "value", ui_value_t::integer, offsetof( sandbox_row_t, m_value ), 0 },
        { "on", ui_value_t::toggle, offsetof( sandbox_row_t, m_on ), 0 },
    };
	host.bind_list( model, "rows", row_fields, 3, rows, sizeof( sandbox_row_t ), &row_count );
	// --hud: the in-run HUD over a sample run instead of a document.
	Config             hud_config;
	sandbox::SampleHud sample_hud( host, hud_config );
	double             hud_us{ };
	std::uint64_t      hud_frames{ };
	// --settings: the settings screen over a fake config instead of a document.
	Config                   config;
	settings::SettingsScreen settings_screen( config, host );
	// --menu: the main menu over a sample store; F1 opens the settings screen.
	sandbox::SampleMenu sample_menu( host, config, settings_screen );
	if( options.m_hud ) {
		if( !sample_hud.start( ) )
			std::printf( "the HUD couldn't start\n" );
	} else if( options.m_menu ) {
		sandbox::add_sample_settings( config );
		if( !settings_screen.install( ) || !sample_menu.start( ) )
			std::printf( "the main menu couldn't start\n" );
	} else if( options.m_settings ) {
		sandbox::add_sample_settings( config );
		if( !settings_screen.install( ) || !settings_screen.open( ) )
			std::printf( "the settings screen couldn't start\n" );
	} else {
		host.add_screen( "document", document.c_str( ) );
		host.open( "document" );
	}
	if( !options.m_hud )
		host.toast( "ui_sandbox: fake data model 'sandbox' (time, frames, rows)", toast_t::info );

	if( !options.m_hidden )
		ShowWindow( window, SW_SHOWNORMAL );

	const DWORD start = GetTickCount( );
	while( !g_sandbox.m_quit ) {
		MSG message{ };
		while( PeekMessageW( &message, nullptr, 0, 0, PM_REMOVE ) ) {
			TranslateMessage( &message );
			DispatchMessageW( &message );
		}

		if( g_sandbox.m_resized ) {
			g_sandbox.m_resized = false;
			RECT client{ };
			GetClientRect( window, &client );
			if( client.right > 0 && client.bottom > 0 ) {
				backend.device_lost( );
				parameters.BackBufferWidth  = static_cast< UINT >( client.right );
				parameters.BackBufferHeight = static_cast< UINT >( client.bottom );
				g_sandbox.m_device->Reset( &parameters );
			}
		}

		++frames;
		std::snprintf( time_text, sizeof( time_text ), "%.2f", ( GetTickCount( ) - start ) / 1000.0 );
		host.dirty( model, "time" );
		host.dirty( model, "frames" );

		g_sandbox.m_device->Clear( 0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_XRGB( 42, 46, 51 ), 1.0f, 0 );
		// --hud: the HUD's frame (its update and the UI's draw) is timed.
		const auto drawn_from = std::chrono::steady_clock::now( );
		if( options.m_hud )
			sample_hud.tick( );
		backend.frame( static_cast< std::int32_t >( parameters.BackBufferWidth ), static_cast< std::int32_t >( parameters.BackBufferHeight ) );
		if( options.m_hud && frames > 5 ) {
			hud_us += std::chrono::duration< double, std::micro >( std::chrono::steady_clock::now( ) - drawn_from ).count( );
			++hud_frames;
		}

		if( !options.m_screenshot.empty( ) && frames == 10 ) {
			std::printf( save_screenshot( g_sandbox.m_device, options.m_screenshot ) ? "saved %s\n" : "couldn't save %s\n", options.m_screenshot.c_str( ) );
			g_sandbox.m_quit = true;
		}
		g_sandbox.m_device->Present( nullptr, nullptr, nullptr, nullptr );
	}

	if( options.m_hud && hud_frames > 0 )
		std::printf( "hud frame: %.1f us average over %llu frames (HUD update and UI draw)\n", hud_us / static_cast< double >( hud_frames ), static_cast< unsigned long long >( hud_frames ) );
	std::printf( "ui warnings: %u\n", backend.warnings( ) );
	backend.detach( );
	g_sandbox.m_device->Release( );
	direct3d->Release( );
	DestroyWindow( window );

	return 0;
}
