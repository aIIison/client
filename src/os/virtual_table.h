#pragma once

#include <cstddef>

namespace p2sr::os {
	// how many slots of its table a virtual destructor takes. GCC gives it two, so each slot after
	// one is one later on Linux than on Windows.
#ifdef _WIN32
	inline constexpr std::size_t destructor_slots{ 1 };
#else
	inline constexpr std::size_t destructor_slots{ 2 };
#endif
}
