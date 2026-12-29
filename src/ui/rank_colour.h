#pragma once

#include "colour.h"

#include <cstdint>

namespace p2sr {
	// a board place's colour, the scale of the boards' website (preview.portal2.sr) in its dark theme: first place
	// has a colour of its own, then blue, green, orange and red to place 500, and grey beyond. on_white: its light theme's, for a
	// selected row.
	rgba_t rank_colour( std::int32_t rank, bool on_white = false ) noexcept;
}
