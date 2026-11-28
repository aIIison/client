#pragma once

namespace p2sr::game {

	// everything platform/ scans for: the renderer chain check, the present hook, window and input (task 1.2). the values for the running OS
	// are in platform/signatures_windows.cpp and platform/signatures_linux.cpp; a
	// null signature means unavailable on that OS, and whatever needs it stays
	// off. every signature has a note in docs/re/. empty until its task adds
	// fields.
	struct platform_signatures_t {
	};

	// Portal 2's values for the running OS.
	const platform_signatures_t& portal2_platform_signatures( ) noexcept;

}
