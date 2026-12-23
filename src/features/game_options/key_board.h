#pragma once

#include <cstdint>
#include <string>
#include <vector>

// the picture on the key map: where every key of the keyboard, the number pad and the mouse is drawn, and what it
// says on the player's layout. portable and UI-free.
namespace p2sr::game_options {
	// the number pad is shown in the mouse's place.
	enum class board_part_t : std::int32_t {
		keyboard,
		number_pad,
		mouse,
	};

	struct board_key_t {
		std::int32_t m_code{ };  // the engine's key (settings_keys.h); 0 for one the game doesn't know
		board_part_t m_part{ };
		std::string  m_label;

		// its box, in the picture's own units.
		float m_left{ };
		float m_top{ };
		float m_width{ };
		float m_height{ };
	};

	// the picture's size: 66 for a key and its gap.
	inline constexpr float board_width{ 1526.0f };
	inline constexpr float board_height{ 416.0f };

	// every key, on the layout of settings::keyboard( ).
	std::vector< board_key_t > board_keys( );

	// the key an arrow goes to from one: the nearest that way whose row or column it shares most, on the parts that
	// show. the key itself when there is none.
	std::size_t next_key( const std::vector< board_key_t >& keys, std::size_t from, std::int32_t across,
	                      std::int32_t down, board_part_t hidden ) noexcept;
}
