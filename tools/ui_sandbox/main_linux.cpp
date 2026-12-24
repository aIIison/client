// ui_sandbox on Linux: the client's UI in a plain SDL2 window with fake data (ui_sandbox --help lists its flags).
// it runs on the game's own DXVK-native and the SDL2 the game uses, loaded in place, never copied. run it through
// ~/.local/share/Steam/ubuntu12_32/steam-runtime/run.sh, which supplies 32-bit SDL2 and the Vulkan loader.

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

	// the game folder: the option, the environment, Steam's default.
	void find_game( std::string& folder ) {
		if( !folder.empty( ) )
			return;

		const char* game = std::getenv( "P2SR_GAME" );
		const char* home = std::getenv( "HOME" );

		if( game && game[ 0 ] )
			folder = game;

		else if( home && home[ 0 ] )
			folder = std::string( home ) + "/.local/share/Steam/steamapps/common/Portal 2";
	}

	// the game takes SDL2 from the Steam runtime, not its own folder, so it is looked up the same way, with the
	// game folder as a fallback.
	void* load_sdl( const std::string& bin ) {
		void* library = p2sr::os::load_library( "libSDL2-2.0.so.0" );

		if( !library )
			library = p2sr::os::load_library( ( bin + "libSDL2-2.0.so.0" ).c_str( ) );

		return library;
	}

	// false when this SDL2 lacks one of them.
	bool bind_sdl( void* library, sdl_t& sdl ) {
		const bool windows = bind( library, "SDL_Init", sdl.m_init ) &&
		                     bind( library, "SDL_CreateWindow", sdl.m_create_window ) &&
		                     bind( library, "SDL_DestroyWindow", sdl.m_destroy_window );
		const bool events = bind( library, "SDL_PollEvent", sdl.m_poll_event ) &&
		                    bind( library, "SDL_GetWindowSize", sdl.m_get_window_size ) &&
		                    bind( library, "SDL_GetError", sdl.m_get_error );

		return windows && events && bind( library, "SDL_Quit", sdl.m_quit );
	}

	// DXVK-native takes the SDL_Window* where Windows takes an HWND.
	D3DPRESENT_PARAMETERS present_parameters( void* window, const p2sr::sandbox::options_t& options ) {
		D3DPRESENT_PARAMETERS parameters{ };
		parameters.Windowed             = TRUE;
		parameters.SwapEffect           = D3DSWAPEFFECT_DISCARD;
		parameters.BackBufferFormat     = D3DFMT_X8R8G8B8;
		parameters.BackBufferWidth      = static_cast< UINT >( options.m_width );
		parameters.BackBufferHeight     = static_cast< UINT >( options.m_height );
		parameters.hDeviceWindow        = reinterpret_cast< HWND >( window );
		parameters.PresentationInterval = D3DPRESENT_INTERVAL_ONE;

		return parameters;
	}

	// the window's events: true once it closes, resized when its size changed.
	bool poll_events( const sdl_t& sdl, bool& resized ) {
		// SDL_Event is a 56-byte union; the UI's own input arrives through
		// the event filter os/ installed on attach.
		alignas( 8 ) std::uint8_t event[ 64 ]{ };
		bool                      quit = false;

		while( sdl.m_poll_event( event ) ) {
			std::uint32_t type{ };
			std::memcpy( &type, event, sizeof( type ) );

			if( type == sdl_quit )
				quit = true;

			else if( type == sdl_window_event && event[ 12 ] == sdl_window_resized )
				resized = true;
		}

		return quit;
	}

	// frames until the window closes.
	void run( p2sr::sandbox::Sandbox& sandbox, const sdl_t& sdl, void* window, D3DPRESENT_PARAMETERS& parameters ) {
		bool quit = false;

		while( !quit ) {
			// the size is read after every event is in.
			bool resized = false;
			quit         = poll_events( sdl, resized );

			if( resized ) {
				int width{ }, height{ };
				sdl.m_get_window_size( window, &width, &height );
				sandbox.resize( parameters, width, height );
			}

			// a frame that fails ends the run.
			if( !sandbox.frame( parameters ) )
				quit = true;
		}
	}
}

int main( int count, char** arguments ) {
	using namespace p2sr;
	sandbox::options_t options = sandbox::parse( count, arguments );
	if( int exit_code; sandbox::exit_for_usage( options, exit_code ) )
		return exit_code;

	find_game( options.m_game );

	sandbox::Sandbox sandbox( options );

	// SDL2 first: DXVK-native needs it (DT_NEEDED) and finds it by soname.
	const std::string bin         = options.m_game + "/bin/linux32/";
	void*             sdl_library = load_sdl( bin );

	if( !sdl_library )
		return fail( "couldn't load SDL2 (run through the Steam runtime's run.sh): %s", dlerror( ) );

	// the functions the sandbox calls.
	sdl_t sdl{ };

	if( !bind_sdl( sdl_library, sdl ) )
		return fail( "this SDL2 lacks a function the sandbox needs%s", "" );

	// the game's own DXVK.
	void* dxvk_library = os::load_library( ( bin + "libdxvk_d3d9.so" ).c_str( ) );

	if( !dxvk_library )
		return fail( "couldn't load the game's DXVK-native: %s", dlerror( ) );

	direct3d_create_fn_t create{ };

	if( !bind( dxvk_library, "Direct3DCreate9", create ) )
		return fail( "libdxvk_d3d9.so has no Direct3DCreate9%s", "" );

	// a window, then a D3D9 device on it.
	if( sdl.m_init( sdl_init_video ) != 0 )
		return fail( "SDL couldn't start video: %s", sdl.m_get_error( ) );

	const std::uint32_t flags = sdl_window_vulkan | sdl_window_resizable |
	                            ( options.m_hidden ? sdl_window_hidden : sdl_window_shown );

	// hidden or not, as asked.
	void* window = sdl.m_create_window( "P2SR UI sandbox", sdl_position_centered, sdl_position_centered,
	                                    options.m_width, options.m_height, flags );

	if( !window )
		return fail( "SDL couldn't create a Vulkan window: %s", sdl.m_get_error( ) );

	IDirect3D9* direct3d = create( D3D_SDK_VERSION );

	if( !direct3d )
		return fail( "DXVK couldn't start (is Vulkan available?)%s", "" );

	D3DPRESENT_PARAMETERS parameters = present_parameters( window, options );
	IDirect3DDevice9*     device{ };

	if( FAILED( direct3d->CreateDevice( D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, parameters.hDeviceWindow,
	                                    D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, &parameters,
	                                    &device ) ) ) {
		direct3d->Release( );
		return fail( "couldn't create a D3D9 device on DXVK%s", "" );
	}

	// start the UI, then run frames until the window closes.
	if( !sandbox.start( device, window ) )
		return 1;

	run( sandbox, sdl, window, parameters );

	// release everything in the opposite order.
	sandbox.stop( );

	// release everything in the opposite order.
	device->Release( );
	direct3d->Release( );
	sdl.m_destroy_window( window );
	sdl.m_quit( );

	return sandbox.jumps( ) == 0 ? 0 : 1;
}
