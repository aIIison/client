#include "platform_signatures.h"

namespace p2sr::game {
	namespace {
		// Portal 2 on Linux. the module names are the renderer chain in docs/re/renderer.md:
		// shaderapidx9.so is the OpenGL renderer there (through libtogl.so).
		platform_signatures_t portal2_linux( ) noexcept {
			platform_signatures_t signatures{ };
			signatures.other_shader_api_module = "shaderapidx9.so";

			// shaderapivk.so's CommitSetViewports (docs/re/display_adjustments.md):
			// GCC tests the width and the height with test/je instead of cmp/je; the two
			// `74 ??` are the branches the display adjustments NOP.
			signatures.viewport_commit_skip =
			    "8B 53 08 85 D2 74 ?? 8B 43 0C 85 C0 74 ?? A1 ?? ?? ?? ?? 83 EC 08 8B 10 53 50 FF 92 BC 00 00 00";

			// CEngineClient::GetMouseDelta, whole, its jump to the launcher's CSDLMgr included: the
			// client reads the mouse there.
			signatures.mouse_delta_code = "A1 ? ? ? ? 0F B6 4C 24 10 8B 10 89 44 24 04 89 4C 24 10 FF 62 54";

			// the function it jumps to, whole: the sums at +0x24 and +0x28, times the window's scale.
			signatures.mouse_sums_code = "8B 44 24 04 66 0F EF C0 8B 54 24 08 F3 0F 2A 40 24 F3 0F 59 80 D0 00 00 00 "
			                             "F3 0F 2C C8 66 0F EF C0 89 0A "
			                             "8B 54 24 0C F3 0F 2A 40 28 F3 0F 59 80 D4 00 00 00 F3 0F 2C C8 89 0A C7 40 "
			                             "28 00 00 00 00 C7 40 24 00 00 "
			                             "00 00 C3";
			return signatures;
		}
	}

	const platform_signatures_t& portal2_platform_signatures( ) noexcept {
		static const platform_signatures_t signatures{ portal2_linux( ) };
		return signatures;
	}
}
