#pragma once

#include "dxvk.h"

#include <string>

// the DXVK that comes with the client, newer than the game's, which scripts/lib/dxvk.ps1 fetches.
// the game's own is never replaced: this copy is loaded first, while the client starts, and the
// loader gives the game the module already loaded under that name (docs/re/renderer.md).
namespace p2sr::boot {
	// the module name shaderapivk imports DXVK by, and where the bundled
	// copy sits in the client folder (os/dxvk.h).
	using os::bundled_dxvk_file;
	using os::dxvk_module_name;

	// loads the bundled DXVK from client_folder, once per process. true when it is the
	// one the game will use; false, with why, when the game keeps its own (the file is
	// missing, the loader refused it, or another copy was loaded first).
	bool load_bundled_dxvk( const std::string& client_folder, std::string& problem );
}
