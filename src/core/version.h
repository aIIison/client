#pragma once

namespace p2sr {
	// the client's version: the release tag without its v ("1.2.3"), or for a
	// build that isn't a release "0.0.0-dev.<commits>+<short hash>", with
	// ".dirty" for local changes, or "0.0.0-dev" outside git (#822,
	// cmake/version.cmake).
	const char* version( ) noexcept;

	// the User-Agent of the client's HTTP requests: P2SR-Client/<version>.
	const char* user_agent( ) noexcept;
}
