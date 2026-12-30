#pragma once

#include "film.h"
#include "layer.h"

#include <cstdint>
#include <limits>
#include <string>

// the line of text low on the film that says what a restart changes, or that the client updates. small and calm, in the
// client's own font, and gone before the logo comes. both systems draw this same picture of it.
namespace p2sr::splash {
	// the line, with a soft shadow, for a window of that size. empty when the font can't be read. fonts: their folder.
	layer_t draw_caption( const std::string& fonts, const std::string& text, std::int32_t width, std::int32_t height );

	// the film's pictures between which it is there, counted from the start.
	struct caption_time_t {
		std::int32_t m_from{ };
		std::int32_t m_until{ ( std::numeric_limits< std::int32_t >::max )( ) };
	};

	// how much of it there is at a picture, from 0 to 1: it breathes.
	float caption_shown( const step_t& step, const caption_time_t& time = { } ) noexcept;
}
