#pragma once

namespace p2sr::game {

	// everything frontend/ scans for: the front-end trims (task 2.6). the values for the running OS
	// are in frontend/signatures_windows.cpp and frontend/signatures_linux.cpp; a
	// null signature means unavailable on that OS, and whatever needs it stays
	// off. every signature has a note in docs/re/. empty until its task adds
	// fields.
	struct frontend_signatures_t {
	};

	// Portal 2's values for the running OS.
	const frontend_signatures_t& portal2_frontend_signatures( ) noexcept;

}
