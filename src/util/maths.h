#pragma once

// the maths constants every folder shares; write none of them out again.
namespace p2sr {
	template < typename value_t >
	inline constexpr value_t pi_v{ static_cast< value_t >( 3.14159265358979323846 ) };

	inline constexpr float pi{ pi_v< float > };

	// an angle times one of these is the same angle in the other unit.
	template < typename value_t >
	inline constexpr value_t radians_per_degree_v{ pi_v< value_t > / static_cast< value_t >( 180 ) };

	inline constexpr float radians_per_degree{ radians_per_degree_v< float > };
	inline constexpr float degrees_per_radian{ 57.29577951308232f };
}
