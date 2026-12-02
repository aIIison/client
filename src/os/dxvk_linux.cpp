#include "dxvk.h"

namespace p2sr::os {
	// the dynamic loader gives a DT_NEEDED entry an object already loaded
	// whose SONAME is the same name; scripts/lib/dxvk.ps1 sets the bundled
	// copy's SONAME to this (docs/re/renderer.md, "The bundled DXVK-native").
	const char* const dxvk_module_name  = "libdxvk_d3d9.so";
	const char* const bundled_dxvk_file = "dxvk/libdxvk_d3d9.so";

	// docs/re/renderer.md, "The bundled DXVK-native": without it the
	// library throws while the device is created.
	const char* const dxvk_environment_name  = "DXVK_WSI_DRIVER";
	const char* const dxvk_environment_value = "SDL2";
}
