#include "dxvk.h"

namespace p2sr::os {
	// the dynamic loader gives a DT_NEEDED entry an object already loaded
	// whose SONAME is the same name; scripts/lib/dxvk.ps1 sets the bundled
	// copy's SONAME to this (docs/re/renderer.md, "The bundled DXVK-native").
	const char* const dxvk_module_name  = "libdxvk_d3d9.so";
	const char* const bundled_dxvk_file = "dxvk/libdxvk_d3d9.so";

	// DXVK-native 3.0 picks its window system by this when the device is created, and
	// throws without it; the game's own 2.0 has SDL2 linked in (docs/re/renderer.md).
	const char* const dxvk_environment_name  = "DXVK_WSI_DRIVER";
	const char* const dxvk_environment_value = "SDL2";
}
