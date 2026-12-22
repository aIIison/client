// ui_sandbox on Linux: the client's UI in a plain SDL2 window with fake data,
// drawn by the same UiBackend and D3D9 render interface the game uses, on the
// game's own DXVK-native (bin/linux32/libdxvk_d3d9.so, loaded from the game
// folder, never copied) and the SDL2 the game uses, from the Steam runtime.
//
//   ui_sandbox [document.rml] [--hud [coop | coop-splits | coop-done | coop-long | long | cm | fullgame | practice | demo | nobar | clean | leave | leave-clean | maps | present | partner-wait | partner-door | partner-stand | partner-fell | partner-join | partner-hold | partner-jump | partner-missed | partner-waited | partner-caught] | --settings [section] | --menu] [--game <Portal 2 folder>] [--width W] [--height H]
//              [--hidden] [--screenshot out.png] [--wait seconds]
//
// Without --game, $P2SR_GAME or Steam's default library is used. Run it like
// the game, through ~/.local/share/Steam/ubuntu12_32/steam-runtime/run.sh,
// which supplies 32-bit SDL2 and the Vulkan loader.
// --hidden never maps the window (--screenshot and --record imply it); --screenshot saves the back buffer (PNG or
// BMP by the name, as on Windows) after half a second, or --wait seconds,
// and exits. --record and --timeline make a recording as on Windows
// (main_windows.cpp).

#include "os.h"
#include "sandbox_common.h"

#include <d3d9.h>
#include <dlfcn.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

	// the few SDL2 entry points the sandbox needs, from its stable ABI.
	// os/window_sdl.cpp decodes the UI's input events with its own private
	// copies of the event constants.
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

	template < typename function_t >
	bool bind( void* library, const char* name, function_t& function ) {
		function = reinterpret_cast< function_t >( p2sr::os::library_symbol( library, name ) );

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
	sandbox::options_t options = sandbox::parse( count, arguments );
	if( int exit_code; sandbox::exit_for_usage( options, exit_code ) )
		return exit_code;
	if( options.m_game.empty( ) ) {
		const char* game = std::getenv( "P2SR_GAME" );
		const char* home = std::getenv( "HOME" );
		if( game && game[ 0 ] )
			options.m_game = game;
		else if( home && home[ 0 ] )
			options.m_game = std::string( home ) + "/.local/share/Steam/steamapps/common/Portal 2";
	}
	sandbox::Sandbox sandbox( options );

	// SDL2 first: DXVK-native needs it (DT_NEEDED) and finds it by soname.
	// The game takes it from the Steam runtime, not its own folder, so it is
	// looked up the same way, with the game folder as a fallback.
	const std::string bin         = options.m_game + "/bin/linux32/";
	void*             sdl_library = os::load_library( "libSDL2-2.0.so.0" );
	if( !sdl_library )
		sdl_library = os::load_library( ( bin + "libSDL2-2.0.so.0" ).c_str( ) );
	if( !sdl_library )
		return fail( "couldn't load SDL2 (run through the Steam runtime's run.sh): %s", dlerror( ) );

	sdl_t sdl{ };
	if( !bind( sdl_library, "SDL_Init", sdl.m_init ) || !bind( sdl_library, "SDL_CreateWindow", sdl.m_create_window ) || !bind( sdl_library, "SDL_DestroyWindow", sdl.m_destroy_window ) ||
	    !bind( sdl_library, "SDL_PollEvent", sdl.m_poll_event ) || !bind( sdl_library, "SDL_GetWindowSize", sdl.m_get_window_size ) || !bind( sdl_library, "SDL_GetError", sdl.m_get_error ) ||
	    !bind( sdl_library, "SDL_Quit", sdl.m_quit ) )
		return fail( "this SDL2 lacks a function the sandbox needs%s", "" );

	void* dxvk_library = os::load_library( ( bin + "libdxvk_d3d9.so" ).c_str( ) );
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

	if( !sandbox.start( device, window ) )
		return 1;

	bool quit = false;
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
			sandbox.resize( parameters, width, height );
		}

		if( !sandbox.frame( parameters ) )
			quit = true;
	}

	sandbox.stop( );
	device->Release( );
	direct3d->Release( );
	sdl.m_destroy_window( window );
	sdl.m_quit( );

	return 0;
}
