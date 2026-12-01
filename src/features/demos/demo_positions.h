#pragma once

#include "game_state.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// where the recording player's origin (feet) was on each recorded tick of a Portal 2
// demo (#256): each packet frame's first command info (its view origin). For
// working out split times from a downloaded run, nothing else. The frame
// layout is Portal 2's demo protocol 4 (docs/re/engine_events.md has the
// header): a command byte, the tick, the split-screen slot, then per
// command: packets and sign-on data carry two command infos (76 bytes each,
// the view origin at +4), two sequence numbers and a length-prefixed body.
namespace p2sr::demos {
	// how far a standing player's eye is above their feet. A demo's view
	// origin is the feet (#430), so this is not for demo positions.
	inline constexpr float standing_eye_height{ 64.0f };

	struct demo_position_t {
		std::int32_t m_tick;
		vector_t     m_origin;
	};

	// the positions of every packet frame at tick 0 or later, in file order.
	// false for a file that isn't a Portal 2 demo or ends inside a frame;
	// positions then holds what was read before the error.
	bool read_positions( const std::uint8_t* bytes, std::size_t size, std::vector< demo_position_t >& positions );

	// the same from a file (UTF-8 path). Reads the whole file: not for the
	// game thread's frame path.
	bool read_positions_file( const std::string& path, std::vector< demo_position_t >& positions );
}
