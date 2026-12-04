#pragma once

#include <cstdint>

// which robot a coop player is. The host plays Atlas, the blue one, and the
// guest P-body, the orange one (in splitscreen, the second player).
namespace p2sr {
	enum class robot_t : std::uint8_t {
		none,  // single player, or not known
		blue,
		orange,
	};

	// "blue" or "orange"; empty for none.
	constexpr const char* robot_name( robot_t robot ) noexcept {
		return robot == robot_t::blue ? "blue" : ( robot == robot_t::orange ? "orange" : "" );
	}
}
