#pragma once

namespace p2sr::game {

	// everything platform/ scans for: the renderer chain check, the present hook, window and input (task 1.2). the values for the running OS
	// are in platform/signatures_windows.cpp and platform/signatures_linux.cpp; a
	// null signature means unavailable on that OS, and whatever needs it stays
	// off. every signature has a note in docs/re/. empty until its task adds
	// fields.
	struct platform_signatures_t {
		// the shader API materialsystem loads when the game is *not* on the
		// -vulkan renderer (docs/re/renderer.md): seeing it loaded instead of
		// shaderapivk means the UI has nothing to draw on.
		const char* other_shader_api_module{ };

		// shaderapivk's CommitSetViewports: the two branches that skip a
		// zero-size viewport (docs/re/display_adjustments.md). the display
		// adjustments NOP them so a hidden split-screen slot's viewport
		// reaches the device; null where it isn't found yet.
		const char* viewport_commit_skip{ };

		// raw_mouse (#1162, docs/re/raw_mouse.md): the start of the input
		// system's virtuals whose fields InputSystemMouse reads, checked
		// before raw_mouse reads them: GetAttachedWindow (slot 41),
		// SetCursorIcon (44), SetMouseCapture (46) and the raw mouse sums'
		// getter (50). null where the raw mouse thread isn't ported.
		const char* attached_window_code{ };
		const char* set_cursor_icon_code{ };
		const char* set_mouse_capture_code{ };
		const char* raw_mouse_accumulators_code{ };
		// the count divider on Windows: the client's two
		// calls of that getter that drop what they read, each from the call's
		// setup to the return right after it: the game takes the mouse, and
		// clears it while it leaves a level. null on Linux, whose getter is
		// told so.
		const char* mouse_taken_read{ };
		const char* mouse_cleared_read{ };
		// the count divider on Linux (#1289): the engine client's
		// GetMouseDelta (slot 161), where the client reads the mouse. null
		// where it reads the input system's sums above.
		const char* mouse_delta_code{ };
	};

	// Portal 2's values for the running OS.
	const platform_signatures_t& portal2_platform_signatures( ) noexcept;

}
