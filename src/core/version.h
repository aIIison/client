#pragma once

namespace p2sr {
	// the client's version, set by the build from the CMake project version.
	const char* version( ) noexcept;

	// the User-Agent of the client's HTTP requests: P2SR-Client/<version>.
	const char* user_agent( ) noexcept;
}
