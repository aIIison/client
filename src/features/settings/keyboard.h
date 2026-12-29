#pragma once

#include "inputsystem/button_code.h"
#include "keyboard_layout.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// the player's keyboard as the game sees it: which of the engine's keys sits in each place that types something, and
// what that key is called on the player's layout. a US keyboard until set_keyboard.
namespace p2sr::settings {
	struct keyboard_key_t {
		std::int32_t m_code{ };     // the engine's code (settings_keys.h); sdk::KEY_NONE for a key the game doesn't know
		std::int32_t m_ui_code{ };  // the code of the key the UI says it is
		char         m_label[ 8 ]{ };
	};

	// one per place, in the order of os::typing_places.
	const std::vector< keyboard_key_t >& keyboard( ) noexcept;

	// the layout the client found as it started; none for a US keyboard.
	void set_keyboard( const os::layout_key_t* keys, std::size_t count );

	// what the player's keyboard says on the key of a code; null for one that types nothing or isn't there.
	const char* keyboard_label( std::int32_t code ) noexcept;

	// the code the game sees for a key the UI named. on Linux the game takes a key for the one in its place on a US
	// keyboard; on Windows only the ` key can differ.
	std::int32_t typed_key( std::int32_t code ) noexcept;
}
