#pragma once

#include <cstddef>
#include <cstdint>

// the player's keyboard layout: what the keys that type something are called on it, and which key of a US keyboard
// the game and the UI take each one for (docs/re/key_codes.md). a key's place is its scan code (set 1): 0x10 is Q on
// a US keyboard, whatever the layout says there.
namespace p2sr::os {
	struct layout_key_t {
		std::uint8_t m_place;       // where it is
		std::uint8_t m_game_place;  // the place on a US keyboard of the key the game takes it for; 0 for none
		std::uint8_t m_ui_place;    // and of the one the UI's key_t (window.h) names; 0 for none
		char         m_label[ 8 ];  // "Q", "\xC3\x96"; empty when the layout can't say
	};

	// the places that type something: the four rows, and the extra key beside a European left Shift.
	inline constexpr std::uint8_t typing_places[]{
	    0x29, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D,  // ` 1 to =
	    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x2B,  // Q to backslash
	    0x1E, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28,              // A to '
	    0x56, 0x2C, 0x2D, 0x2E, 0x2F, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35,              // < then Z to /
	};
	inline constexpr std::size_t typing_place_count{ sizeof( typing_places ) };

	// the layout in use as the client starts, which the game reads then too: one entry per typing place, in their
	// order. how many were written; 0 when the OS doesn't say.
	std::size_t keyboard_layout( layout_key_t* keys, std::size_t size ) noexcept;
}
