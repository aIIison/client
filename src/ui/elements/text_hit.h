#pragma once

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Types.h>

// where in its text the mouse is, for screens that select text (the
// console, #311); mouse_events.h adds it to their mouse events.
namespace p2sr {
	// the byte offset into element's text (its text descendants' text, in
	// order, joined) of the character boundary nearest point, in the
	// context's pixels. 0 for an element without text.
	int text_offset_at( Rml::Element* element, Rml::Vector2f point );
}
