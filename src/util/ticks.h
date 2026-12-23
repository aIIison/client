#pragma once

#include <cmath>
#include <cstdint>

// the one pair of conversions between game ticks and the centiseconds the game and the boards show. everything
// that shows a time goes through these, so it reads the same everywhere.
namespace p2sr {
	// Portal 2 runs 60 ticks a second; game_state_t says so per tick too.
	inline constexpr float ticks_per_second{ 60.0f };
	inline constexpr float default_interval_per_tick{ 1.0f / ticks_per_second };

	// a tick count in hundredths of a second as the game shows it: the CM result writer truncates,
	// cvttss2si( seconds * 100.0f ) in ScoreboardTempUpdate (docs/re/coop.md), so 1 tick at 60 a second is 1.67
	// and reads 0.01. negative counts truncate toward zero like the game; 0 for no interval.
	inline std::int64_t ticks_to_centiseconds( std::int64_t ticks, float interval ) noexcept {
		if( !( interval > 0.0f ) )
			return 0;

		const std::int64_t whole = ticks < 0 ? -ticks : ticks;
		const double       rate  = std::round( 1.0 / static_cast< double >( interval ) );

		std::int64_t centiseconds{ };

		// a whole tick rate (60 for Portal 2) is divided out in integers: the float interval 1/60 isn't exact,
		// and an exact multiple like 3 ticks must stay 5, never 4.99 truncated to 4.
		if( rate >= 1.0 && std::fabs( rate * static_cast< double >( interval ) - 1.0 ) < 1e-6 )
			centiseconds = whole * 100 / static_cast< std::int64_t >( rate );
		else
			centiseconds = static_cast< std::int64_t >( static_cast< double >( whole ) *
			                                            static_cast< double >( interval ) * 100.0 );

		return ticks < 0 ? -centiseconds : centiseconds;
	}

	// the ticks a time in centiseconds stands for, exact for every whole tick count, also where the game's float
	// sum shows one cent less. 0 for a negative time or no interval.
	inline std::int32_t ticks_from_centiseconds( std::int32_t centiseconds, float interval ) noexcept {
		if( !( interval > 0.0f ) || centiseconds < 0 )
			return 0;

		// the game truncated, so its seconds lie in [ centiseconds, centiseconds + 1 ) / 100; the middle of that
		// range rounds to the tick the time came from.
		const double seconds = ( static_cast< double >( centiseconds ) + 0.5 ) / 100.0;
		return static_cast< std::int32_t >( std::lround( seconds / static_cast< double >( interval ) ) );
	}
}
