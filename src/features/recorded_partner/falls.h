#pragma once

#include "replay.h"

#include <cstdint>
#include <vector>

// what falls in our game with nobody's hand in it goes the way the run's did, as long after it left its place:
// falls_from finds the run's falls, fall_tick which of them ours is on, Replay::fall plays them.
// a dropper lets its cube fall a little differently every time, and where and when it lands decides the route.
namespace p2sr::recorded_partner {
	// how far down in one go is a fall, in units: a cube is 40 high.
	inline constexpr float fall_least{ 64.0f };

	// the way ends once the run's stays this near to its end, in units.
	inline constexpr float fall_still{ 1.0f };

	// ours falls once it goes down this far a tick, in units.
	inline constexpr float fall_slowest{ 0.5f };

	// what stays this near to a place, in units, lies there.
	inline constexpr float fall_rest{ 0.1f };

	// ours is on a fall's way when it is this near to it at the same height, in
	// units, and goes down as fast to within this, in units a tick.
	inline constexpr float fall_reach{ 48.0f };
	inline constexpr float fall_speed_reach{ 2.0f };

	// and how far a height can lie from the time since it left its place, in ticks:
	// the doors under one push it about for so long, or let it go at once.
	inline constexpr std::int32_t fall_spread{ 48 };

	// how often our objects are looked for, in server ticks (one made since then is taken up on its way), how
	// long one is still before it lies, how near the run's time counts as its time, and how long ours eases
	// onto the way.
	inline constexpr std::int32_t fall_look_ticks{ 15 };

	// the run's falls, by tick, from what either robot's demo shows (read_carried's objects, each by tick): the
	// cubes and balls that fell from where they lay or were made, until they lay still, were taken or were lost
	// from sight. one a player let go of isn't one until it has lain still.
	void falls_from( const std::vector< demos::object_place_t >& own,
	                 const std::vector< demos::object_place_t >& others, std::vector< partner_fall_t >& falls );

	// the tick of a fall's way at which the run's was as high as ours, which goes
	// down so far a tick; -1 when ours isn't on that way.
	std::int32_t fall_tick( const partner_fall_t& fall, const vector_t& ours, float down ) noexcept;
}
