#pragma once

#include "window.h"

#include <cstdint>

namespace Rml {
	class Context;
}

// Ctrl+F in every screen with a search (#642): the screen's find field, an
// input that carries the attribute, takes the focus with its text selected.
// Escape empties the field first; on an empty field it does what it always
// does (leave the screen). Nothing is looked for until a key asks.
//   <input type="text" find-field="" .../>
namespace p2sr::find_field {
	inline constexpr const char* attribute{ "find-field" };

	enum class action_t : std::uint8_t {
		none,   // not this key
		focus,  // Ctrl+F
		clear,  // Escape while the field with text has the focus
	};

	// what a key press does; filled: the focused element is a find field
	// with text in it.
	action_t action_for( const os::input_event_t& event, bool filled ) noexcept;

	// handles the key in the screen that has the focus. true when it did, so
	// nothing else acts on it.
	bool deliver( Rml::Context& context, const os::input_event_t& event );
}
