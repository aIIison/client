#pragma once

#include <cstddef>

namespace p2sr::game {

	// everything engine/ scans for. the values for the running OS are in
	// engine/signatures_windows.cpp and engine/signatures_linux.cpp; a null
	// signature means unavailable on that OS, and whatever needs it stays off.
	// every signature has a note in docs/re/.
	struct engine_signatures_t {
		// the file name of every module portal2_modules_t looks up. a null
		// name leaves that module empty, and whatever needs it stays off.
		const char* engine_module{ };
		const char* input_system_module{ };
		const char* client_module{ };
		const char* material_system_module{ };
		const char* surface_module{ };
		const char* vgui_module{ };
		const char* shader_api_module{ };
		const char* dxvk_d3d9_module{ };
		const char* vulkan_module{ };
		const char* vstdlib_module{ };
		const char* tier0_module{ };

		// tier0's colored console print has C++ linkage, so its export name is
		// the compiler's mangling of ConColorMsg( const Color&, const char*, ... ).
		const char* con_color_msg_export{ };

		// the client module's path relative to the game root, with '/'
		// separators, used to verify that the loaded copy belongs to this
		// installation.
		const char* client_path{ };

		// shaderapivk stores its D3D9 device in a global; the operand at
		// xref_dxvk_device_global is that global's address.
		const char*    dxvk_device{ };
		std::ptrdiff_t xref_dxvk_device_global{ };
	};

	// Portal 2's values for the running OS.
	const engine_signatures_t& portal2_engine_signatures( ) noexcept;

}
