#pragma once

namespace p2sr {
	// the client's version: the release tag without its v ("1.2.3"), or
	// "0.0.0-dev" for a build that isn't a release (CMakeLists.txt, P2SR_VERSION).
	const char* version( ) noexcept;

	// the User-Agent of the client's HTTP requests: P2SR-Client/<version>.
	const char* user_agent( ) noexcept;
}
