#pragma once

#include "demo_files/demo_gates.h"
#include "game_state.h"
#include "robot.h"

#include <array>
#include <cstdint>
#include <vector>

// portals as surfaces: whether one of ours serves for one of the run's, how far
// beside it stands, and where another can be placed.
namespace p2sr::recorded_partner {
	// a player's two live portals, where they stand now; each only when placed.
	struct live_pair_t {
		bool     m_has_first;
		bool     m_has_second;
		vector_t m_first;
		vector_t m_second;
	};

	// how near the run's place a portal must land to be the run's own, in units.
	inline constexpr float portal_reach{ 48.0f };

	// a portal this near another's plane is on its surface, in units: one on
	// a surface beside it (a floor by a wall) is at least half a portal off.
	inline constexpr float portal_surface_reach{ 8.0f };

	// how near a gate's middle, in units, the run's path went through it.
	inline constexpr float gate_reach{ 128.0f };

	// whose portals a robot's are: blue's fired by player 1, orange's by 2; 0 for none.
	std::int32_t portal_owner( robot_t robot ) noexcept;

	// a portal at position does a portal gate's job for the partner: it is on the run's portal's surface and its
	// opening overlaps the run's. the partner is put on its own path and crosses where the run did, so it needs the
	// runner's portal there, not at the run's exact spot.
	bool serves( const demos::gate_t& gate, const vector_t& position ) noexcept;

	// how far a live portal stands beside the recorded one on the same wall, floor or ceiling: level, 0
	// within its reach (serves).
	// false on any other surface, and on a slanted one, where a level step leaves the plane.
	bool portal_shift( const demos::gate_t& gate, const vector_t& position, vector_t& shift ) noexcept;

	// a portal's middle, corners and the middles of its sides.
	std::array< vector_t, 9 > portal_spots( const vector_t& place, const vector_t& angles ) noexcept;

	// a portal of the run's can go to its place without overlapping one of the live ones.
	bool place_free( const demos::gate_t& gate, const std::vector< vector_t >& live ) noexcept;

	// the place nearest to a portal's of the run's on its surface where it takes down none of the live ones:
	// itself, or right beside, over or under one of them. false when there is none.
	// usable says whether a portal can stand at a place.
	using usable_fn_t = bool ( * )( void* context, const vector_t& at );
	bool place_clear( const demos::gate_t& gate, const std::vector< vector_t >& live, usable_fn_t usable, void* context,
	                  vector_t& place );
}
