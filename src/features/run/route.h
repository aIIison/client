#pragma once

#include "game_state.h"
#include "run/comparison.h"
#include "ticks.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace p2sr::ghost {
	struct sample_t;
}

// the way of a recorded run, thinned to the few corners the route line is drawn with.
namespace p2sr::route_line {
	// the most of WorldDraw's shapes the line takes.
	inline constexpr std::size_t max_shapes{ 48 };

	// how much of the way the line covers: this many ticks behind the player, and ahead of them.
	inline constexpr float ticks_behind{ 12.0f };
	inline constexpr float ticks_ahead{ 8.0f * ticks_per_second };

	// a corner of the line, at the feet.
	struct corner_t {
		float    m_tick;  // the line's ticks up to here (route_t::m_line_ticks)
		vector_t m_position;
		bool     m_after_portal;  // the run came out of a portal here: no line leads to it
	};

	// a run's way, made once, on the ghost's worker, when the run loads.
	struct route_t {
		// where the run was every few units, and when: what the player's place is matched with (match_path).
		std::vector< timer::path_point_t > m_path;

		// the run's ticks up to each point of the path, without those it stood still.
		std::vector< std::int32_t > m_line_ticks;

		// the points of the path that come right after a portal trip.
		std::vector< std::size_t > m_portal_exits;

		// what is drawn: the path without the points that lie on a straight line.
		std::vector< corner_t > m_corners;
	};

	void build_route( const ghost::sample_t* samples, std::size_t count, route_t& route );

	// the point of the path where the run was at one of its ticks.
	std::size_t point_at( const route_t& route, std::int32_t tick ) noexcept;
}
