#pragma once

#include <string>

// the newer DXVK that comes with the client (newer_dxvk, #383): p2boost's
// tested build, which scripts/lib/dxvk.ps1 fetches and puts in the client
// folder. the game's own bin/dxvk_d3d9.dll is never replaced: this copy is
// loaded first, and the loader gives the game the module already loaded
// under that name (docs/re/renderer.md). the core loads it while p2sr.exe
// starts, before launcher.dll and the engine.
namespace p2sr::boot {
	// the module name shaderapivk imports DXVK by. the bundled copy keeps it.
	inline constexpr const char* dxvk_module_name = "dxvk_d3d9.dll";

	// where the bundled copy sits, relative to the client folder.
	inline constexpr const char* bundled_dxvk_file = "dxvk/dxvk_d3d9.dll";

	// loads the bundled DXVK from client_folder, once per process. true when
	// it is the DXVK module the game will use; false, with why, when the
	// game keeps its own (the file is missing, the loader refused it, or
	// another dxvk_d3d9.dll was loaded first).
	bool load_bundled_dxvk( const std::string& client_folder, std::string& problem );
}
