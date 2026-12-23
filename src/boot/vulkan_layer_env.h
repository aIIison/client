#pragma once

#include <string>

// the client's Vulkan layer (platform/vulkan_layer.h) goes into the Vulkan loader's
// environment before the game's renderer makes its instance. its manifest is written
// into the user data folder and names the core's own library; nothing goes into the
// game folder.
namespace p2sr::boot {
	// the manifest for library (the core's full path), as the loader reads it.
	std::string vulkan_layer_manifest( const std::string& library );

	// writes the manifest into folder (only when it changed) and adds both to the
	// loader's variables. false, with why, when it can't be written: the client's own
	// pacing runs then.
	bool install_vulkan_layer( const std::string& library, const std::string& folder, std::string& problem );
}
