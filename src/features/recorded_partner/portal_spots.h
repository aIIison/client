#pragma once

#include "demo_files/demo_gates.h"
#include "game_state.h"
#include "robot.h"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

// portals as surfaces: whether one of ours serves for one of the run's, how far
// beside it stands, and where another can be placed.
namespace p2sr::recorded_partner {
	// a portal's opening, in units.
	inline constexpr float portal_width{ 64.0f };
	inline constexpr float portal_height{ 112.0f };

	// how near the run's place a portal must land to be the run's own, in units.
	inline constexpr float portal_reach{ 48.0f };

	// a portal this near another's plane is on its surface, in units: one on
	// a surface beside it (a floor by a wall) is at least half a portal off.
	inline constexpr float portal_surface_reach{ 8.0f };

	// how near a gate's middle, in units, the run's path went through it.
	inline constexpr float gate_reach{ 128.0f };

	// whose portals a robot's are: blue's fired by player 1, orange's by 2; 0 for none.
	std::int32_t portal_owner( robot_t robot ) noexcept;

	// a portal at position does a portal gate's job for the partner: it is on the run's portal's surface and
	// its opening overlaps the run's (less than a portal's width and height apart along that surface).
	// the partner is put on its own path, so it crosses where the run did: it needs the runner's portal
	// there, not at the run's exact spot. on Lasers blue's first portal 2, 108 units along the wall, isn't.
	bool serves( const demos::gate_t& gate, const vector_t& position ) noexcept;

	// how far a live portal stands beside the recorded one on the same wall, floor or ceiling: level, 0
	// within its reach (serves).
	// false on any other surface, and on a slanted one, where a level step leaves the plane.
	bool portal_shift( const demos::gate_t& gate, const vector_t& position, vector_t& shift ) noexcept;

	// a portal's middle, corners and the middles of its sides.
	std::array< vector_t, 9 > portal_spots( const vector_t& place, const vector_t& angles ) noexcept;

	// the place nearest to a portal's of the run's on its surface where it takes down none of the live ones:
	// itself, or right beside, over or under one of them. false when there is none.
	// usable says whether a portal can stand at a place.
	bool place_clear( const demos::gate_t& gate, const std::vector< vector_t >& live,
	                  const std::function< bool( const vector_t& ) >& usable, vector_t& place );
}
