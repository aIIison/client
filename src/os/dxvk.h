#pragma once

// the names the bundled DXVK goes by on each OS (newer_dxvk, #383, Linux
// #389), next to os.h like shell.h: the module name shaderapivk imports
// DXVK by, which the bundled copy keeps so the loader hands the game the
// copy already loaded, and where the copy sits in the client folder.
// dxvk_windows.cpp and dxvk_linux.cpp define them.
namespace p2sr::os {
	// Windows: dxvk_d3d9.dll. Linux: libdxvk_d3d9.so, the SONAME the game's
	// own DXVK-native has and shaderapivk.so's DT_NEEDED names.
	extern const char* const dxvk_module_name;

	// relative to the client folder.
	extern const char* const bundled_dxvk_file;

	// a variable the bundled copy needs in the environment before it starts,
	// set unless whoever started the game set it: on Linux DXVK-native 3.0
	// picks its window system at run time from DXVK_WSI_DRIVER and stops
	// without it (the game's own 2.0 links SDL2 in); SDL2, as the game uses.
	// null on Windows.
	extern const char* const dxvk_environment_name;
	extern const char* const dxvk_environment_value;
}
