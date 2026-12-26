#pragma once

#include <cstdint>

namespace p2sr {
	// a sound starts that has a subtitle, as the server tells the client (docs/re/subtitles.md).
	struct caption_t {
		std::uint32_t m_key;      // a hash of the sound's name
		float         m_seconds;  // how long it lasts
	};
}
