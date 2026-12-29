#pragma once

#include <cstdint>

// the buttons a user command holds down (the public SDK's in_buttons.h).
namespace p2sr::sdk {

	inline constexpr std::uint32_t IN_ATTACK{ 1u << 0 };
	inline constexpr std::uint32_t IN_JUMP{ 1u << 1 };
	inline constexpr std::uint32_t IN_DUCK{ 1u << 2 };
	inline constexpr std::uint32_t IN_FORWARD{ 1u << 3 };
	inline constexpr std::uint32_t IN_BACK{ 1u << 4 };
	inline constexpr std::uint32_t IN_USE{ 1u << 5 };
	inline constexpr std::uint32_t IN_MOVELEFT{ 1u << 9 };
	inline constexpr std::uint32_t IN_MOVERIGHT{ 1u << 10 };
	inline constexpr std::uint32_t IN_ATTACK2{ 1u << 11 };
	inline constexpr std::uint32_t IN_ZOOM{ 1u << 19 };

	// while the partner's view is held open.
	inline constexpr std::uint32_t IN_REMOTE_VIEW{ 1u << 28 };

}
