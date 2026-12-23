#pragma once

#include "keyboard_layout.h"
#include "window.h"

#include <cstddef>
#include <cstdint>

// the player's layout as SDL2 has it. SDL counts a key's place by its scancode and says what it types by its keycode.
// nothing here calls SDL, so the tests run it on every OS.
namespace p2sr::os {
	struct sdl_layout_t {
		// both in the order of typing_places.
		std::int32_t m_typed[ typing_place_count ];      // the SDL_Keycode each place types
		std::uint8_t m_ui_places[ typing_place_count ];  // layout_key_t::m_ui_place
	};

	// SDL_GetKeyFromScancode, or a test's own.
	using key_from_scancode_fn_t = std::int32_t ( * )( std::int32_t scancode );

	// no two places are the same key to the UI, so a key it names tells where that key is.
	sdl_layout_t read_sdl_layout( key_from_scancode_fn_t key_from_scancode ) noexcept;

	// the same as os::keyboard_layout gives it.
	std::size_t layout_keys( const sdl_layout_t& layout, layout_key_t* keys, std::size_t size ) noexcept;

	// the UI's key for one pressed. a layout the player switched to since then goes by what the key types.
	key_t key_from_press( const sdl_layout_t& layout, std::int32_t scancode, std::int32_t keycode ) noexcept;
}
