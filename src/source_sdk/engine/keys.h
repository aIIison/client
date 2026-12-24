#pragma once

#include "game_modules.h"
#include "global.h"

#include <cstddef>
#include <cstdint>

namespace p2sr::sdk {

	// a key in the engine's table of them, which goes by their codes (docs/re/savestates.md, "Held keys").
	struct KeyInfo_t {
		const char*  m_pKeyBinding;
		std::uint8_t m_flags;  // whether it is down, and who took its press
		std::uint8_t m_unknown_5[ 3 ];
	};

	static_assert( sizeof( KeyInfo_t ) == 8, "KeyInfo_t ABI changed" );

	inline constexpr std::size_t key_count{ 674 };

	// the first key's flags, where Key_Event reads a key's.
	inline Global< std::uint8_t > first_key_flags{ engine, "04 F5 [? ? ? ?] 8A D0 C0 EA",
	                                               "0F B6 04 F5 [? ? ? ?] 0F 94 C2 89 C1 C0 E9 03 83 E1 01 38 D1" };

}
