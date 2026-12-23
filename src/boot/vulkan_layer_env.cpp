#include "vulkan_layer_env.h"

#include "files.h"
#include "json.h"
#include "user_data.h"
#include "vulkan_layer.h"

#include <filesystem>
#include <system_error>

namespace p2sr::boot {
	namespace {
		constexpr const char* manifest_name{ "p2sr_low_latency.json" };
	}

	std::string vulkan_layer_manifest( const std::string& library ) {
		// format 1.1.2: a layer with the interface-2 negotiation entry. its
		// own library resolves to the core the game already has loaded.
		return std::string{ "{\n"
		                    "  \"file_format_version\": \"1.1.2\",\n"
		                    "  \"layer\": {\n"
		                    "    \"name\": " } +
		       json::quoted( VulkanLayer::layer_name ) +
		       ",\n"
		       "    \"type\": \"GLOBAL\",\n"
		       "    \"library_path\": " +
		       json::quoted( library ) +
		       ",\n"
		       "    \"api_version\": \"1.3.0\",\n"
		       "    \"implementation_version\": \"1\",\n"
		       "    \"description\": \"P2SR Client: Reflex and Anti-Lag 2 for Low latency\"\n"
		       "  }\n"
		       "}\n";
	}

	bool install_vulkan_layer( const std::string& library, const std::string& folder, std::string& problem ) {
		std::error_code error;
		std::filesystem::create_directories( std::filesystem::u8path( folder ), error );

		const std::string path     = folder + "/" + manifest_name;
		const std::string manifest = vulkan_layer_manifest( library );
		std::string       current;

		if( ( !read_file( path, current ) || current != manifest ) && !write_file( path, manifest ) ) {
			problem = "the client's Vulkan layer manifest couldn't be written to " + folder;
			return false;
		}

		os::add_environment_list( "VK_ADD_LAYER_PATH", folder );
		os::add_environment_list( "VK_INSTANCE_LAYERS", VulkanLayer::layer_name );

		return true;
	}
}
