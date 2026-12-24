#include "platform_signatures.h"

namespace p2sr::game {
	namespace {
		// Portal 2 on Windows. the module names are the renderer chain in
		// docs/re/renderer.md; the patterns are in their own notes.
		platform_signatures_t portal2_windows( ) noexcept {
			platform_signatures_t signatures{ };
			// clang-format off: a byte pattern stays one line.
			signatures.other_shader_api_module = "shaderapidx9.dll";
			// CommitSetViewports, 0x100127b7: cmp [esi+8],0 ; je ; cmp [esi+0xc],0 ; je ; then SetViewport (slot 47).
			signatures.viewport_commit_skip = "83 7E 08 00 74 ?? 83 7E 0C 00 74 ?? A1 ?? ?? ?? ?? 8B 08 8B 91 BC 00 00 00";
			// clang-format on
			return signatures;
		}
	}

	const platform_signatures_t& portal2_platform_signatures( ) noexcept {
		static const platform_signatures_t signatures{ portal2_windows( ) };
		return signatures;
	}
}
