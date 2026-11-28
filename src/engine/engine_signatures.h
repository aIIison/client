#pragma once

#include <cstddef>

namespace p2sr::game {

	// everything engine/ scans for. the values for the running OS are in
	// engine/signatures_windows.cpp and engine/signatures_linux.cpp; a null
	// signature means unavailable on that OS, and whatever needs it stays off.
	// every signature has a note in docs/re/.
	struct engine_signatures_t {
		// the client module's path relative to the game root, used to verify
		// that the loaded copy belongs to this installation.
		const char* client_path{ };

		// shaderapivk stores its D3D9 device in a global; the operand at
		// xref_dxvk_device_global is that global's address.
		const char*    dxvk_device{ };
		std::ptrdiff_t xref_dxvk_device_global{ };
	};

	// Portal 2's values for the running OS.
	const engine_signatures_t& portal2_engine_signatures( ) noexcept;

}
