#include "platform_signatures.h"

namespace p2sr::game {

	namespace {
		// Portal 2 on Linux. module names, not byte patterns: see the
		// renderer chain in docs/re/renderer.md. shaderapidx9.so is the
		// OpenGL renderer there (through libtogl.so).
		platform_signatures_t portal2_linux( ) noexcept {
			platform_signatures_t signatures{ };
			signatures.other_shader_api_module = "shaderapidx9.so";

			// shaderapivk.so's CommitSetViewports (#510,
			// docs/re/display_adjustments.md): GCC tests the width and the
			// height with test/je instead of cmp/je; the two `74 ??` are the
			// branches the display adjustments NOP.
			signatures.viewport_commit_skip =
			    "8B 53 08 85 D2 74 ?? 8B 43 0C 85 C0 74 ?? A1 ?? ?? ?? ?? 83 EC 08 8B 10 53 50 FF 92 BC 00 00 00";

			// raw_mouse's thread (#1162) isn't ported: the game reads the mouse
			// through SDL here, with no window message per report (#1165). the
			// count divider acts where the client reads those counts:
			// CEngineClient::GetMouseDelta (#1289), whole, its jump to the
			// launcher's CSDLMgr included.
			signatures.mouse_delta_code = "A1 ? ? ? ? 0F B6 4C 24 10 8B 10 89 44 24 04 89 4C 24 10 FF 62 54";
			return signatures;
		}
	}

	const platform_signatures_t& portal2_platform_signatures( ) noexcept {
		static const platform_signatures_t signatures{ portal2_linux( ) };
		return signatures;
	}

}
