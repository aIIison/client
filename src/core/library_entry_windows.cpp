#include "boot_launch.h"
#include "core_start.h"
#include "game_modules.h"
#include "os.h"
#include "text_windows.h"
#include "version.h"
#include "vulkan_layer.h"

#include <Windows.h>

#include <string>
#include <vector>

// what p2sr.exe and the Vulkan loader call in the core on Windows.
namespace p2sr {
	namespace {
		// the client's switches from the game's command line, split once the way the MSVC runtime builds argv.
		boot::launch_options_t launch_options( ) {
			std::vector< std::string > arguments;

			for( const boot::argument_t& argument : boot::split_command_line( os::to_utf8( GetCommandLineW( ) ) ) )
				arguments.push_back( argument.m_value );

			return boot::parse_launch_options( arguments );
		}
	}
}

// p2sr.exe calls this after loading the core and before LauncherMain, on the main thread and outside the loader lock:
// the client's features install here, before any game module loads. the core reads its switches from the game's command
// line, which p2sr.exe set. 0 when the client can't start (no user data folder); the game still runs then.
extern "C" __declspec( dllexport ) int p2sr_core_start( ) {
	return p2sr::start_core( p2sr::launch_options( ) ) ? 1 : 0;
}

// p2sr.exe calls this once LauncherMain has returned, before the process ends.
extern "C" __declspec( dllexport ) void p2sr_core_stop( ) {
	p2sr::stop_core( );
}

// lets p2sr.exe check that it loaded the core from the same build.
extern "C" __declspec( dllexport ) const char* p2sr_core_version( ) {
	return p2sr::version( );
}

// the Vulkan loader's way into the client's layer: the layer's manifest names this library. VKAPI_CALL is __stdcall
// here, whose name the linker decorates; the loader asks for the plain one.
#pragma comment( linker, "/EXPORT:vkNegotiateLoaderLayerInterfaceVersion=_vkNegotiateLoaderLayerInterfaceVersion@4" )
extern "C" p2sr::vk::VkResult __stdcall vkNegotiateLoaderLayerInterfaceVersion(
    p2sr::vk::VkNegotiateLayerInterface* version ) {
	return p2sr::VulkanLayer::negotiate( version );
}

BOOL WINAPI DllMain( HINSTANCE instance, DWORD reason, LPVOID reserved ) {
	static_cast< void >( reserved );

	if( reason == DLL_PROCESS_ATTACH ) {
		DisableThreadLibraryCalls( instance );

		// a test run's log stays in its own -p2sr_data folder.
		p2sr::use_user_data( p2sr::launch_options( ) );

		// p2sr.exe loads the core before launcher.dll; if engine.dll is already here, something else loaded us and the
		// log says so.
		p2sr::early_log( p2sr::os::find_module( p2sr::sdk::module_files::engine ) ? "[p2sr] loaded after engine"
		                                                                          : "[p2sr] loaded before engine" );
	}

	return TRUE;
}
