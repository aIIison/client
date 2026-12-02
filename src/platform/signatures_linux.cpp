#include "platform_signatures.h"

namespace p2sr::game {

	namespace {
		// Portal 2 on Linux. module names, not byte patterns: see the
		// renderer chain in docs/re/renderer.md. shaderapidx9.so is the
		// OpenGL renderer there (through libtogl.so).
		platform_signatures_t portal2_linux( ) noexcept {
			platform_signatures_t signatures{ };
			signatures.other_shader_api_module = "shaderapidx9.so";
			// viewport_commit_skip: not ported yet, the Linux binaries weren't on
			// the host (#510, docs/re/display_adjustments.md); the display
			// adjustments run without the zero-size viewport patch.
			return signatures;
		}
	}

	const platform_signatures_t& portal2_platform_signatures( ) noexcept {
		static const platform_signatures_t signatures{ portal2_linux( ) };
		return signatures;
	}

}
