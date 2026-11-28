#include "engine_signatures.h"

namespace p2sr::game {

	namespace {

		// Portal 2 build 23973718 on Windows.
		engine_signatures_t portal2_windows( ) noexcept {
			engine_signatures_t signatures{ };
			signatures.client_path             = "portal2\\bin\\client.dll";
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
