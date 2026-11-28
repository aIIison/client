// ui_sandbox on Linux: the client's UI in a plain SDL2 window with fake data,
// drawn by the same UiBackend and D3D9 render interface the game uses, on the
// game's own DXVK-native (bin/linux32/libdxvk_d3d9.so, loaded from the game
// folder, never copied) and the SDL2 the game uses, from the Steam runtime.
//
//   ui_sandbox [document.rml] [--hud | --settings | --menu] [--game <Portal 2 folder>] [--width W] [--height H]
//              [--hidden] [--screenshot out.bmp]
//
// Without --game, $P2SR_GAME or Steam's default library is used. Run it like
// the game, through ~/.local/share/Steam/ubuntu12_32/steam-runtime/run.sh,
// which supplies 32-bit SDL2 and the Vulkan loader.
// --hidden never maps the window; --screenshot saves the back buffer after
// half a second and exits.

#include "config.h"
#include "sample_hud.h"
#include "sample_menu.h"
#include "sample_settings.h"
#include "settings/settings_screen.h"
#include "ui.h"
#include "ui_backend.h"
#include "version.h"

#include <d3d9.h>
#include <dlfcn.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

	// one row of the fake list 'sandbox.rows' (test/list.rml shows it).
	struct sandbox_row_t {
		char         m_name[ 32 ];
		std::int32_t m_value;
		bool         m_on;
	};
	// the few SDL2 entry points the sandbox needs, from its stable ABI.
	constexpr std::uint32_t sdl_init_video        = 0x20;
	constexpr std::uint32_t sdl_window_shown      = 0x4;
	constexpr std::uint32_t sdl_window_hidden     = 0x8;
	constexpr std::uint32_t sdl_window_resizable  = 0x20;
	constexpr std::uint32_t sdl_window_vulkan     = 0x10000000;
	constexpr int           sdl_position_centered = 0x2FFF0000;
	constexpr std::uint32_t sdl_quit              = 0x100;
	constexpr std::uint32_t sdl_window_event      = 0x200;
	constexpr std::uint8_t  sdl_window_resized    = 6;  // SDL_WINDOWEVENT_SIZE_CHANGED

	struct sdl_t {
		int ( *m_init )( std::uint32_t flags );
		void* ( *m_create_window )( const char* title, int x, int y, int width, int height, std::uint32_t flags );
		void ( *m_destroy_window )( void* window );
		int ( *m_poll_event )( void* event );
		void ( *m_get_window_size )( void* window, int* width, int* height );
		const char* ( *m_get_error )( );
		void ( *m_quit )( );
	};

	using direct3d_create_fn_t = IDirect3D9* (*)( UINT version );

	struct options_t {
		std::string  m_document;
		std::string  m_screenshot;
		std::string  m_game;
		std::int32_t m_width{ 1600 };
		std::int32_t m_height{ 900 };
		bool         m_hidden{ };
		bool         m_hud{ };
		bool         m_settings{ };
		bool         m_menu{ };
	};

	std::string executable_folder( ) {
		char          path[ 4096 ]{ };
		const ssize_t length = readlink( "/proc/self/exe", path, sizeof( path ) - 1 );
		std::string   folder = length > 0 ? std::string( path, static_cast< std::size_t >( length ) ) : std::string( "./ui_sandbox" );

		return folder.substr( 0, folder.rfind( '/' ) );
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
			else if( argument == "--game" && index + 1 < count )
				options.m_game = arguments[ ++index ];
			else if( argument == "--width" && index + 1 < count )
				options.m_width = std::atoi( arguments[ ++index ] );
			else if( argument == "--height" && index + 1 < count )
				options.m_height = std::atoi( arguments[ ++index ] );
			else
				options.m_document = argument;
		}

		if( options.m_game.empty( ) ) {
			const char* game = std::getenv( "P2SR_GAME" );
			const char* home = std::getenv( "HOME" );
			if( game && game[ 0 ] )
				options.m_game = game;
			else if( home && home[ 0 ] )
				options.m_game = std::string( home ) + "/.local/share/Steam/steamapps/common/Portal 2";
		}

		return options;
	}

	template < typename function_t >
	bool bind( void* library, const char* name, function_t& function ) {
		function = reinterpret_cast< function_t >( dlsym( library, name ) );

		return function != nullptr;
	}

	int fail( const char* format, const char* detail ) {
		std::printf( format, detail );
		std::printf( "\n" );

		return 1;
	}
}

int main( int count, char** arguments ) {
	using namespace p2sr;
	const options_t   options  = parse( count, arguments );
	const std::string ui       = executable_folder( ) + "/ui";
	const std::string document = options.m_document.empty( ) ? std::string{ "test/test.rml" } : options.m_document;
	std::printf( "ui_sandbox %s: %s\n", version( ), document.c_str( ) );

	// SDL2 first: DXVK-native needs it (DT_NEEDED) and finds it by soname.
	// The game takes it from the Steam runtime, not its own folder, so it is
	// looked up the same way, with the game folder as a fallback.
	const std::string bin         = options.m_game + "/bin/linux32/";
	void*             sdl_library = dlopen( "libSDL2-2.0.so.0", RTLD_NOW | RTLD_GLOBAL );
	if( !sdl_library )
		sdl_library = dlopen( ( bin + "libSDL2-2.0.so.0" ).c_str( ), RTLD_NOW | RTLD_GLOBAL );
	if( !sdl_library )
		return fail( "couldn't load SDL2 (run through the Steam runtime's run.sh): %s", dlerror( ) );

	sdl_t sdl{ };
	if( !bind( sdl_library, "SDL_Init", sdl.m_init ) || !bind( sdl_library, "SDL_CreateWindow", sdl.m_create_window ) || !bind( sdl_library, "SDL_DestroyWindow", sdl.m_destroy_window ) ||
	    !bind( sdl_library, "SDL_PollEvent", sdl.m_poll_event ) || !bind( sdl_library, "SDL_GetWindowSize", sdl.m_get_window_size ) || !bind( sdl_library, "SDL_GetError", sdl.m_get_error ) ||
	    !bind( sdl_library, "SDL_Quit", sdl.m_quit ) )
		return fail( "this SDL2 lacks a function the sandbox needs%s", "" );

	void* dxvk_library = dlopen( ( bin + "libdxvk_d3d9.so" ).c_str( ), RTLD_NOW );
	if( !dxvk_library )
		return fail( "couldn't load the game's DXVK-native: %s", dlerror( ) );

	direct3d_create_fn_t create{ };
	if( !bind( dxvk_library, "Direct3DCreate9", create ) )
		return fail( "libdxvk_d3d9.so has no Direct3DCreate9%s", "" );

	if( sdl.m_init( sdl_init_video ) != 0 )
		return fail( "SDL couldn't start video: %s", sdl.m_get_error( ) );

	const std::uint32_t flags  = sdl_window_vulkan | sdl_window_resizable | ( options.m_hidden ? sdl_window_hidden : sdl_window_shown );
	void*               window = sdl.m_create_window( "P2SR UI sandbox", sdl_position_centered, sdl_position_centered, options.m_width, options.m_height, flags );
	if( !window )
		return fail( "SDL couldn't create a Vulkan window: %s", sdl.m_get_error( ) );

	IDirect3D9* direct3d = create( D3D_SDK_VERSION );
	if( !direct3d )
		return fail( "DXVK couldn't start (is Vulkan available?)%s", "" );

	// DXVK-native takes the SDL_Window* where Windows takes an HWND.
	D3DPRESENT_PARAMETERS parameters{ };
	parameters.Windowed             = TRUE;
	parameters.SwapEffect           = D3DSWAPEFFECT_DISCARD;
	parameters.BackBufferFormat     = D3DFMT_X8R8G8B8;
	parameters.BackBufferWidth      = static_cast< UINT >( options.m_width );
	parameters.BackBufferHeight     = static_cast< UINT >( options.m_height );
	parameters.hDeviceWindow        = reinterpret_cast< HWND >( window );
	parameters.PresentationInterval = D3DPRESENT_INTERVAL_ONE;
	IDirect3DDevice9* device{ };
	if( FAILED( direct3d->CreateDevice( D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, parameters.hDeviceWindow, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, &parameters, &device ) ) ) {
		direct3d->Release( );
		return fail( "couldn't create a D3D9 device on DXVK%s", "" );
	}

	UiBackend& backend = UiBackend::instance( );
	UiBackend::set_log_sink( []( const char* line ) {
		std::fputs( line, stdout );
	} );
	if( !backend.attach( device, options.m_hidden ? nullptr : window, ui.c_str( ) ) ) {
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

	const auto start = std::chrono::steady_clock::now( );
	bool       quit  = false;
	while( !quit ) {
		// SDL_Event is a 56-byte union; the UI's own input arrives through
		// the event filter os/ installed on attach.
		alignas( 8 ) std::uint8_t event[ 64 ]{ };
		bool                      resized = false;
		while( sdl.m_poll_event( event ) ) {
			std::uint32_t type{ };
			std::memcpy( &type, event, sizeof( type ) );
			if( type == sdl_quit )
				quit = true;
			else if( type == sdl_window_event && event[ 12 ] == sdl_window_resized )
				resized = true;
		}

		if( resized ) {
			int width{ }, height{ };
			sdl.m_get_window_size( window, &width, &height );
			if( width > 0 && height > 0 ) {
				backend.device_lost( );
				parameters.BackBufferWidth  = static_cast< UINT >( width );
				parameters.BackBufferHeight = static_cast< UINT >( height );
				device->Reset( &parameters );
			}
		}

		const double seconds = std::chrono::duration< double >( std::chrono::steady_clock::now( ) - start ).count( );
		++frames;
		std::snprintf( time_text, sizeof( time_text ), "%.2f", seconds );
		host.dirty( model, "time" );
		host.dirty( model, "frames" );

		device->Clear( 0, nullptr, D3DCLEAR_TARGET, D3DCOLOR_XRGB( 42, 46, 51 ), 1.0f, 0 );
		// --hud: the HUD's frame (its update and the UI's draw) is timed.
		const auto drawn_from = std::chrono::steady_clock::now( );
		if( options.m_hud )
			sample_hud.tick( );
		backend.frame( static_cast< std::int32_t >( parameters.BackBufferWidth ), static_cast< std::int32_t >( parameters.BackBufferHeight ) );
		if( options.m_hud && frames > 5 ) {
			hud_us += std::chrono::duration< double, std::micro >( std::chrono::steady_clock::now( ) - drawn_from ).count( );
			++hud_frames;
		}

		// fonts and images load on the first frames; half a second covers
		// them even on a software Vulkan driver.
		if( !options.m_screenshot.empty( ) && seconds > 0.5 && frames >= 10 ) {
			std::printf( save_back_buffer( device, options.m_screenshot.c_str( ) ) ? "saved %s\n" : "couldn't save %s\n", options.m_screenshot.c_str( ) );
			quit = true;
		}
		device->Present( nullptr, nullptr, nullptr, nullptr );
	}

	if( options.m_hud && hud_frames > 0 )
		std::printf( "hud frame: %.1f us average over %llu frames (HUD update and UI draw)\n", hud_us / static_cast< double >( hud_frames ), static_cast< unsigned long long >( hud_frames ) );
	std::printf( "ui warnings: %u\n", backend.warnings( ) );
	backend.detach( );
	device->Release( );
	direct3d->Release( );
	sdl.m_destroy_window( window );
	sdl.m_quit( );

	return 0;
}
