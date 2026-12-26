#pragma once

#include <cstddef>

namespace p2sr::os {
	// how big a page of memory is on x86, for what is worked out without asking the system; page_size( ) asks it.
	inline constexpr std::size_t page_bytes{ 0x1000 };
}
