#include "engine_signatures.h"

namespace p2sr::game {

	namespace {

		// Portal 2 build 23973718 on Windows.
		engine_signatures_t portal2_windows( ) noexcept {
			engine_signatures_t signatures{ };
			signatures.engine_module           = "engine.dll";
			signatures.input_system_module     = "inputsystem.dll";
			signatures.client_module           = "client.dll";
			signatures.material_system_module  = "materialsystem.dll";
			signatures.surface_module          = "vguimatsurface.dll";
			signatures.vgui_module             = "vgui2.dll";
			signatures.shader_api_module       = "shaderapivk.dll";
			signatures.dxvk_d3d9_module        = "dxvk_d3d9.dll";
			signatures.vulkan_module           = "vulkan-1.dll";
			signatures.vstdlib_module          = "vstdlib.dll";
			signatures.tier0_module            = "tier0.dll";
			signatures.con_color_msg_export    = "?ConColorMsg@@YAXABVColor@@PBDZZ";
			signatures.client_path             = "portal2/bin/client.dll";
			signatures.dxvk_device             = "53 8B CE E8 ? ? ? ? 68 ? ? ? ? 8B CE 89 1D ? ? ? ? E8 ? ? ? ? 8B 55 08";
			signatures.xref_dxvk_device_global = 17;
			return signatures;
		}

	}

	const engine_signatures_t& portal2_engine_signatures( ) noexcept {
		static const engine_signatures_t signatures{ portal2_windows( ) };
		return signatures;
	}

}
