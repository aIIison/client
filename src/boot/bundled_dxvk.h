#pragma once

#include "dxvk.h"

#include <string>

// the newer DXVK that comes with the client (newer_dxvk, #383, Linux #389):
// p2boost's tested build, which scripts/lib/dxvk.ps1 fetches and puts in the
// client folder (the release's d3d9.dll on Windows, its DXVK-native
// libdxvk_d3d9.so on Linux). the game's own DXVK is never replaced: this
// copy is loaded first, and the loader gives the game the module already
// loaded under that name (docs/re/renderer.md). the core loads it while the
// boot binary starts, before the launcher and the engine.
namespace p2sr::boot {
	// the module name shaderapivk imports DXVK by, and where the bundled
	// copy sits in the client folder (os/dxvk.h).
	using os::bundled_dxvk_file;
	using os::dxvk_module_name;

	// loads the bundled DXVK from client_folder, once per process. true when
	// it is the DXVK module the game will use; false, with why, when the
	// game keeps its own (the file is missing, the loader refused it, or
	// another dxvk_d3d9.dll was loaded first).
	bool load_bundled_dxvk( const std::string& client_folder, std::string& problem );
}
