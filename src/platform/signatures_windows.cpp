#include "platform_signatures.h"

namespace p2sr::game {

	namespace {
		// Portal 2 on Windows. module names, not byte patterns: see the
		// renderer chain in docs/re/renderer.md.
		platform_signatures_t portal2_windows( ) noexcept {
			platform_signatures_t signatures{ };
			signatures.other_shader_api_module = "shaderapidx9.dll";
			return signatures;
		}
	}

	const platform_signatures_t& portal2_platform_signatures( ) noexcept {
		static const platform_signatures_t signatures{ portal2_windows( ) };
		return signatures;
	}

}
