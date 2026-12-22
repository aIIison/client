#pragma once

#include "replay.h"

namespace p2sr::recorded_partner {
	// a dropper lets its cube or ball fall a little differently every time, and
	// where and when it lands decides what the route can do with it. so what falls
	// in our game with nobody's hand in it goes the way the run's did, from the
	// tick ours starts to fall.

	// how far down in one go is a fall, in units: a cube is 40 high.
	inline constexpr float fall_least{ 64.0f };
	// ours falls once it goes down this far a tick, in units: a cube that lies
	// still can sink a little.
	inline constexpr float fall_slowest{ 0.5f };
	// ours is on a fall's way when it is this near to it at the same height, in
	// units, and goes down as fast to within this, in units a tick.
	inline constexpr float fall_reach{ 48.0f };
	inline constexpr float fall_speed_reach{ 2.0f };
	// how often our objects are looked for, in server ticks: one made since then
	// is taken up on its way.
	inline constexpr std::int32_t fall_look_ticks{ 15 };

	// the run's falls, by tick: what either robot's demo shows (read_carried's
	// objects, each by tick) of the cubes and balls that started to fall from rest
	// or where they were made, until they lay still, were taken or were lost
	// from sight. one a player let go of isn't one until it has lain still.
	void falls_from( const std::vector< demos::object_place_t >& own, const std::vector< demos::object_place_t >& others, std::vector< partner_fall_t >& falls );

	// the tick of a fall's way at which the run's was as high as ours, which goes
	// down so far a tick; -1 when ours isn't on that way.
	std::int32_t fall_tick( const partner_fall_t& fall, const vector_t& ours, float down ) noexcept;
}
