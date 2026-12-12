#pragma once

#include "avatar_cache.h"

#include <cstdint>

namespace p2sr::sandbox {
	// a made-up Steam picture: a figure on a colour of its own, as Steam's
	// default avatars look; the colour follows the id.
	void draw_sample_avatar( std::uint64_t id, avatar_t& out );
}
