#pragma once

namespace p2sr::game {
	// everything platform/ scans for, with the running OS's values in signatures_windows.cpp and
	// signatures_linux.cpp. null means unavailable on that OS, and whatever needs it stays off.
	// every signature has a note in docs/re/.
	struct platform_signatures_t {
		// the shader API materialsystem loads when the game is *not* on the -vulkan renderer
		// (docs/re/renderer.md): with it, the UI has nothing to draw on.
		const char* other_shader_api_module{ };

		// shaderapivk's CommitSetViewports: the two branches that skip a zero-size viewport
		// (docs/re/display_adjustments.md), which the display adjustments NOP.
		const char* viewport_commit_skip{ };
	};

	// Portal 2's values for the running OS.
	const platform_signatures_t& portal2_platform_signatures( ) noexcept;
}
