#pragma once

#include <string>

// the client's Vulkan layer (platform/vulkan_layer.h, #1177) goes into the
// Vulkan loader's environment while p2sr starts, before the game's renderer
// makes its Vulkan instance. its manifest is written into the user data
// folder's vulkan/ and names the core's own library, in the client folder.
// nothing is written into the game folder.
namespace p2sr::boot {
	// the manifest for library (the core's full path), as the loader reads it.
	std::string vulkan_layer_manifest( const std::string& library );

	// writes the manifest into folder (only when it changed) and adds folder
	// to VK_ADD_LAYER_PATH and the layer to VK_INSTANCE_LAYERS. false, with
	// why, when the manifest can't be written: the client's pacing runs.
	bool install_vulkan_layer( const std::string& library, const std::string& folder, std::string& problem );
}
