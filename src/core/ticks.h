#pragma once

#include <cmath>
#include <cstdint>

namespace p2sr {
	// the ticks a time in centiseconds stands for. the game turns its seconds
	// into centiseconds by truncating (ScoreboardTempUpdate and the boards,
	// docs/re/coop.md), so the seconds lie in [centiseconds, centiseconds + 1)
	// / 100; the middle of that range rounds to the tick the time came from.
	// exact for every whole tick count, the float sum's one cent short
	// included. 0 for a negative time or no interval.
	inline std::int32_t ticks_from_centiseconds( std::int32_t centiseconds, float interval ) noexcept {
		if( !( interval > 0.0f ) || centiseconds < 0 )
			return 0;

		const double seconds = ( static_cast< double >( centiseconds ) + 0.5 ) / 100.0;
		return static_cast< std::int32_t >( std::lround( seconds / static_cast< double >( interval ) ) );
	}
}
