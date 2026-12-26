#pragma once

#include <cstddef>

// how coordinates and unit vectors are packed into bits (the public SDK's coordsize.h).
namespace p2sr::sdk {

	// a coordinate's integer and its fraction, which counts steps of one over the denominator.
	inline constexpr std::size_t COORD_INTEGER_BITS{ 14 };
	inline constexpr std::size_t COORD_FRACTIONAL_BITS{ 5 };
	inline constexpr int         COORD_DENOMINATOR{ 1 << COORD_FRACTIONAL_BITS };

	// the same in the world's middle, and in low precision.
	inline constexpr std::size_t COORD_INTEGER_BITS_MP{ 11 };
	inline constexpr std::size_t COORD_FRACTIONAL_BITS_MP_LOWPRECISION{ 3 };
	inline constexpr int         COORD_DENOMINATOR_LOWPRECISION{ 1 << COORD_FRACTIONAL_BITS_MP_LOWPRECISION };

	// a part of a unit vector.
	inline constexpr std::size_t NORMAL_FRACTIONAL_BITS{ 11 };
	inline constexpr int         NORMAL_DENOMINATOR{ ( 1 << NORMAL_FRACTIONAL_BITS ) - 1 };

}
