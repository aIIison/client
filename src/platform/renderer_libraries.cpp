#include "renderer_libraries.h"

#include "bundled_dxvk.h"
#include "client.h"
#include "os.h"
#include "user_data.h"
#include "vulkan_layer.h"
#include "vulkan_layer_env.h"

#include <cstdint>
#include <filesystem>
#include <string>

namespace p2sr {
	namespace {
		// without ours the game draws through its own, and p2sr_status says why.
		void install_dxvk( Client& client ) {
			std::string problem;
			const bool  loaded = boot::load_bundled_dxvk( Client::core_folder( ), problem );

			client.require( loaded, ( "the game draws through its own, slower DXVK: " + problem ).c_str( ) );
		}

		// p2sr_status says why, and the probe finds the vendor's latency path without it.
		void leave_layer_out( const char* why ) {
			vulkan_layer( ).set_boot_problem( why );
			vulkan_layer( ).start_probe( );
		}

		// under the client's DXVK, which is loaded by now.
		void place_layer_under_dxvk( ) {
			const std::uintptr_t dxvk = os::find_module( os::dxvk_module_name );

			if( !dxvk || !vulkan_layer( ).place_under( dxvk ) )
				leave_layer_out(
				    "the client's Vulkan layer couldn't be put under DXVK in a game run as administrator" );
		}

		// the renderer makes its Vulkan instance once. the layer loads in every game, as a window's vsync and the display
		// times need it, and it measured free (docs/performance.md).
		void install_layer( const Client& client ) {
			// development: the cost measure, or a driver that minds it.
			if( os::environment_variable( "P2SR_NO_VULKAN_LAYER" ) == "1" ) {
				leave_layer_out( "the client's Vulkan layer is off for this start (P2SR_NO_VULKAN_LAYER)" );
				return;
			}

			// where the loader ignores its environment (a game run as administrator), it goes straight under DXVK
			// instead: only one of the two ways, so it never loads twice. P2SR_VULKAN_LAYER_UNDER_DXVK=1 takes that
			// way in any game (tests).
			if( os::loader_ignores_environment( ) || os::environment_variable( "P2SR_VULKAN_LAYER_UNDER_DXVK" ) == "1" ) {
				place_layer_under_dxvk( );
				return;
			}

			// the loader's environment: a manifest in the user data folder names the core library.
			const std::uintptr_t core =
			    os::module_containing( reinterpret_cast< const void* >( &VulkanLayer::negotiate ) );

			const std::string           path   = core ? os::module_path( core ) : std::string{ };
			const std::filesystem::path folder = std::filesystem::u8path( client.user_data( ) ) / "vulkan";
			std::string                 problem;

			if( path.empty( ) || !boot::install_vulkan_layer( path, folder.u8string( ), problem ) )
				leave_layer_out( "the client's Vulkan layer manifest couldn't be written" );
		}
	}

	void install_renderer_libraries( Client& client ) {
		// DXVK writes its log next to the game executable unless told otherwise; it reads this as it loads.
		os::set_environment_default( "DXVK_LOG_PATH", client.user_data( ) + "/logs" );

		// in a 32-bit game DXVK lets go of the shaders it made while loading, to save memory, and makes them again in the
		// frame that needs them: up to 25 ms at the first portal (docs/performance.md, "Hitches in a run"). it keeps them.
		os::set_environment_default( "DXVK_CONFIG", "dxvk.trackPipelineLifetime = False" );

		install_dxvk( client );
		install_layer( client );
	}
}
