#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

// what every screen's event handlers share: RmlUi's key identifiers, as RML
// hands them over (ev.key_identifier), and the numbers event arguments
// carry. header-only and free of RmlUi's headers, like ui.h.
namespace p2sr::ui_key {
	inline constexpr std::int32_t space{ 1 };
	inline constexpr std::int32_t digit_0{ 2 };
	inline constexpr std::int32_t digit_9{ 11 };
	inline constexpr std::int32_t a{ 12 };
	inline constexpr std::int32_t b{ 13 };
	inline constexpr std::int32_t c{ 14 };
	inline constexpr std::int32_t f{ 17 };
	inline constexpr std::int32_t g{ 18 };
	inline constexpr std::int32_t h{ 19 };
	inline constexpr std::int32_t i{ 20 };
	inline constexpr std::int32_t m{ 24 };
	inline constexpr std::int32_t n{ 25 };
	inline constexpr std::int32_t o{ 26 };
	inline constexpr std::int32_t p{ 27 };
	inline constexpr std::int32_t r{ 29 };
	inline constexpr std::int32_t s{ 30 };
	inline constexpr std::int32_t v{ 33 };
	inline constexpr std::int32_t w{ 34 };
	inline constexpr std::int32_t x{ 35 };
	inline constexpr std::int32_t z{ 37 };
	inline constexpr std::int32_t numpad_0{ 51 };
	inline constexpr std::int32_t numpad_9{ 60 };
	inline constexpr std::int32_t numpad_enter{ 61 };
	inline constexpr std::int32_t tab{ 70 };
	inline constexpr std::int32_t enter{ 72 };
	inline constexpr std::int32_t escape{ 81 };
	inline constexpr std::int32_t page_up{ 86 };
	inline constexpr std::int32_t page_down{ 87 };
	inline constexpr std::int32_t end{ 88 };
	inline constexpr std::int32_t home{ 89 };
	inline constexpr std::int32_t left{ 90 };
	inline constexpr std::int32_t up{ 91 };
	inline constexpr std::int32_t right{ 92 };
	inline constexpr std::int32_t down{ 93 };
	inline constexpr std::int32_t del{ 99 };
	inline constexpr std::int32_t f1{ 107 };
	inline constexpr std::int32_t f2{ 108 };

	// the letter or digit a key types, lowercase ('a', '7'); 0 for any other
	// key. for type-to-jump in lists.
	inline char character( std::int32_t key ) noexcept {
		if( key >= a && key <= z )
			return static_cast< char >( 'a' + ( key - a ) );
		if( key >= digit_0 && key <= digit_9 )
			return static_cast< char >( '0' + ( key - digit_0 ) );
		if( key >= numpad_0 && key <= numpad_9 )
			return static_cast< char >( '0' + ( key - numpad_0 ) );

		return 0;
	}
}

// a key capture (a key binder waiting for the next key, an open dropdown):
// while an element with id element_id shows in an open screen (the first
// shown one: hidden elements may carry the id too, e.g. every row's dropdown
// list in a data-for), the UI hands every key press,
// mouse button and wheel notch to it as one event named event, instead of
// letting RmlUi act on it (Space and Enter would click the focused button,
// Tab move the focus, a click press what is under the cursor, the wheel
// scroll). A click inside the element itself still reaches its buttons. The
// event carries key_identifier (RmlUi's, 0 for none), button (0 left,
// 1 right, 2 middle, 3 and 4 the side buttons, -1 for none) and wheel (-1 up,
// 1 down, 0 for none):
//   <div id="key-capture" data-if="capturing" data-event-keycapture="captured(ev.key_identifier, ev.button, ev.wheel)">
namespace p2sr::ui_capture {
	inline constexpr const char* element_id{ "key-capture" };
	// a capture element with this class (the theme's .reveal.hidden) is
	// fading out and captures nothing more.
	inline constexpr const char* hidden_class{ "hidden" };
	inline constexpr const char* event{ "keycapture" };
}

// where in its text the mouse is (a text field's click or drag, selecting
// text): mouse events (mousedown, mousemove, mouseup, click, dblclick) inside
// an element that carries the attribute carry text_offset, the byte offset
// into the element's text (every text inside it, in order, joined) of the
// character boundary nearest the mouse:
//   <div text-hit="" data-event-mousedown="press(ev.text_offset)"><span>{{ a }}</span><span>{{ b }}</span></div>
// the nearest such element around the mouse counts; elsewhere the parameter
// is missing.
namespace p2sr::ui_text_hit {
	inline constexpr const char* attribute{ "text-hit" };
	inline constexpr const char* parameter{ "text_offset" };
}

// the screen's size, for a drag that sizes something (the console's bottom
// edge, #1228): mouse events (as for text-hit) inside an element that
// carries the attribute carry screen_height, the screen's height in pixels,
// and dp_ratio, its pixels per dp (the Interface scale):
//   <body screen-size="" data-event-mousemove="drag(ev.mouse_y, ev.screen_height, ev.dp_ratio)">
namespace p2sr::ui_screen_size {
	inline constexpr const char* attribute{ "screen-size" };
	inline constexpr const char* height{ "screen_height" };
	inline constexpr const char* dp{ "dp_ratio" };
}

namespace p2sr {
	// event argument index as a whole number. arguments arrive as text, and
	// RmlUi may hand integers over as "3.000000". false, leaving value as it
	// was, when the argument is missing or isn't a number.
	inline bool argument_number( const char* const* arguments, std::size_t count, std::int32_t& value, std::size_t index = 0 ) noexcept {
		if( index >= count || !arguments || !arguments[ index ] )
			return false;

		char*      end    = nullptr;
		const long parsed = std::strtol( arguments[ index ], &end, 10 );
		if( end == arguments[ index ] || ( *end != '\0' && *end != '.' ) )
			return false;

		value = static_cast< std::int32_t >( parsed );
		return true;
	}

	// event argument index as text; "" when it is missing.
	inline const char* text_argument( const char* const* arguments, std::size_t count, std::size_t index = 0 ) noexcept {
		return index < count && arguments && arguments[ index ] ? arguments[ index ] : "";
	}

	// event argument index as a number, fractions kept (a dp ratio). false,
	// leaving value as it was, when the argument is missing or isn't a number.
	inline bool argument_decimal( const char* const* arguments, std::size_t count, float& value, std::size_t index = 0 ) noexcept {
		if( index >= count || !arguments || !arguments[ index ] )
			return false;

		char*       end    = nullptr;
		const float parsed = std::strtof( arguments[ index ], &end );
		if( end == arguments[ index ] || *end != '\0' || !std::isfinite( parsed ) )
			return false;

		value = parsed;
		return true;
	}
}
