#pragma once

namespace p2sr::os {
	// whether this build is for Linux, to pick one of two values the game has.
#ifdef _WIN32
	inline constexpr bool linux_build{ false };
#else
	inline constexpr bool linux_build{ true };
#endif
}
