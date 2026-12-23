#pragma once

// the names the bundled DXVK goes by on each OS (newer_dxvk).
namespace p2sr::os {
	// the module name shaderapivk imports DXVK by. the bundled copy keeps it, so the
	// loader hands the game the copy already loaded.
	extern const char* const dxvk_module_name;

	// where that copy sits, relative to the client folder.
	extern const char* const bundled_dxvk_file;

	// a variable it needs in the environment before it starts, set unless whoever
	// started the game set it; null on Windows.
	extern const char* const dxvk_environment_name;
	extern const char* const dxvk_environment_value;
}
