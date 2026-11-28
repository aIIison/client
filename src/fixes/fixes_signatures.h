#pragma once

namespace p2sr::game {

	// everything fixes/ scans for: the performance fixes (task 2.7). the values for the running OS
	// are in fixes/signatures_windows.cpp and fixes/signatures_linux.cpp; a
	// null signature means unavailable on that OS, and whatever needs it stays
	// off. every signature has a note in docs/re/. empty until its task adds
	// fields.
	struct fixes_signatures_t {
	};

	// Portal 2's values for the running OS.
	const fixes_signatures_t& portal2_fixes_signatures( ) noexcept;

}
