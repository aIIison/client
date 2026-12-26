#pragma once

// how far Source's world goes (the public SDK's worldsize.h).
namespace p2sr::sdk {

	// from its middle to a side, and from one side to the other.
	inline constexpr int   MAX_COORD_INTEGER{ 16384 };
	inline constexpr float MAX_COORD_FLOAT{ 16384.0f };
	inline constexpr int   COORD_EXTENT{ 2 * MAX_COORD_INTEGER };

}
