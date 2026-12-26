#include "boot_launch.h"
#include "core_start.h"
#include "game_modules.h"
#include "os.h"
#include "text.h"
#include "version.h"
#include "vulkan_layer.h"

#include <dlfcn.h>

#include <cstdlib>
#include <string>
#include <vector>

// how the core starts in the game on Linux: preloaded, it takes the place of the C library's start.
namespace p2sr {
	namespace {
		// LD_PRELOAD reaches every process p2sr's command starts: the start script, Steam's runtime tools, and the
		// game. only the game binary is ours to start in.
		bool in_game( ) {
			return base_name( os::executable_path( ) ) == "portal2_linux";
		}

		// takes every p2sr_core.so out of LD_PRELOAD, so what the game starts (Steam helpers, xdg-open, a crash
		// reporter) doesn't load the core. entries are separated by ':' or blanks, as ld.so reads them.
		void leave_preload( ) {
			const char* current = std::getenv( "LD_PRELOAD" );
			if( !current )
				return;

			std::string kept;
			std::string entry;

			for( const char* cursor = current;; ++cursor ) {
				const char value = *cursor;
				const bool blank = value == ' ' || value == '\t';

				if( value != ':' && value != '\0' && !blank ) {
					entry += value;
					continue;
				}

				// an entry ends here: keep it when it isn't the core.
				if( !entry.empty( ) && base_name( entry ) != "p2sr_core.so" )
					kept += ( kept.empty( ) ? "" : ":" ) + entry;

				entry.clear( );

				if( value == '\0' )
					break;
			}

			// what is left goes back.
			if( kept.empty( ) )
				unsetenv( "LD_PRELOAD" );
			else
				setenv( "LD_PRELOAD", kept.c_str( ), 1 );
		}

		using main_fn_t = int ( * )( int, char**, char** );

		bool      g_in_game{ };
		main_fn_t g_main{ };

		// the game's main, with the client started first: what p2sr_core_start does on Windows, before the engine
		// loads. and stopped after it, as p2sr_core_stop does there.
		int start_then_main( int count, char** arguments, char** environment ) {
			start_core( boot::parse_launch_options( std::vector< std::string >( arguments, arguments + count ) ) );
			const int result = g_main( count, arguments, environment );
			stop_core( );

			return result;
		}

		// runs when the dynamic loader initialises the core, before portal2_linux's main when preloaded; glibc hands it
		// the program's arguments. the client can't start here, as the core's own globals (g_client among them) may not
		// be constructed yet: it starts from __libc_start_main below.
		__attribute__( ( constructor ) ) void load( int count, char** arguments, char** ) {
			if( !in_game( ) )
				return;

			g_in_game = true;
			leave_preload( );

			// a test run's log stays in its own -p2sr_data folder.
			use_user_data( boot::parse_launch_options( std::vector< std::string >( arguments, arguments + count ) ) );

			// loaded by p2sr, engine.so comes much later (LauncherMain); if it is already here, something else loaded
			// us and the log says so.
			early_log( os::find_module( sdk::module_files::engine ) ? "[p2sr] loaded after engine"
			                                                        : "[p2sr] loaded before engine" );
		}
	}
}

// the C library calls the program's main from here, after every library's initialisers ran and before main loads
// anything: after the core's globals exist and before launcher.so and the engine load, the point p2sr_core_start has on
// Windows.

extern "C" __attribute__( ( visibility( "default" ) ) ) int __libc_start_main(
    p2sr::main_fn_t main, int count, char** arguments, void* init, void* fini, void* rtld_fini, void* stack_end ) {
	using start_main_fn_t      = int ( * )( p2sr::main_fn_t, int, char**, void*, void*, void*, void* );
	static const auto original = reinterpret_cast< start_main_fn_t >( dlsym( RTLD_NEXT, "__libc_start_main" ) );

	if( !original )
		std::abort( );

	// preloaded, this definition comes first: it starts the client in the game and hands everything else to the C
	// library's own unchanged.
	if( p2sr::g_in_game && main ) {
		p2sr::g_main = main;
		main         = &p2sr::start_then_main;
	}

	return original( main, count, arguments, init, fini, rtld_fini, stack_end );
}

// lets the boot step and tools check which build the core is.
extern "C" __attribute__( ( visibility( "default" ) ) ) const char* p2sr_core_version( ) {
	return p2sr::version( );
}

// the Vulkan loader's way into the client's layer: the layer's manifest names this library.
extern "C" __attribute__( ( visibility( "default" ) ) ) p2sr::vk::VkResult vkNegotiateLoaderLayerInterfaceVersion(
    p2sr::vk::VkNegotiateLayerInterface* version ) {
	return p2sr::VulkanLayer::negotiate( version );
}
