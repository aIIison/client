#pragma once

#include "render/ui_image.h"

#include <cstdint>

namespace p2sr::splash {
	// a picture over the film, as sharp as the screen is, and its top left corner in the window, in pixels. empty when it
	// couldn't be drawn.
	struct layer_t {
		image_t      m_image;
		std::int32_t m_left{ };
		std::int32_t m_top{ };
	};
}
