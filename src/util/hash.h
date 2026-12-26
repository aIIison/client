#pragma once

#include <cstdint>

// scattering numbers, for the place of one in a table or a key made of it.
namespace p2sr {
	// Knuth's multiplicative hash: numbers that lie side by side end up far apart in the 32 bits.
	constexpr std::uint32_t spread( std::uint32_t value ) noexcept {
		return value * 2654435761u;
	}
}
