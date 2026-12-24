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

		// the start of the input system's virtuals whose fields InputSystemMouse reads
		// (docs/re/raw_mouse.md): GetAttachedWindow (slot 41), SetCursorIcon (44),
		// SetMouseCapture (46) and the raw mouse sums' getter (50).
		const char* attached_window_code{ };
		const char* set_cursor_icon_code{ };
		const char* set_mouse_capture_code{ };
		const char* raw_mouse_accumulators_code{ };

		// the count divider on Windows: the client's two calls of that getter that drop what
		// they read, each from the call's setup to the return right after it. the game takes
		// the mouse, and clears it while it leaves a level.
		const char* mouse_taken_read{ };
		const char* mouse_cleared_read{ };

		// the count divider on Linux: the engine client's GetMouseDelta (slot 161), where the
		// client reads the mouse. it is told when the game drops a read.
		const char* mouse_delta_code{ };

		// Linux: the launcher's function behind it (CSDLMgr, slot 21), whose sums the raw mouse thread adds to.
		const char* mouse_sums_code{ };
	};

	// Portal 2's values for the running OS.
	const platform_signatures_t& portal2_platform_signatures( ) noexcept;
}
