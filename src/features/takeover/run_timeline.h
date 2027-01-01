#pragma once

#include "recorded_partner/run_demo.h"
#include "run_points.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// a run from its start to its end: how fast the runner is, and what happens when. a takeover's point is a moment of it.
// its times are ticks since the run's start. read_timeline( ) goes through the whole run, so it is called on the thread
// that read the demo.
namespace p2sr::takeover {
	struct run_timeline_t {
		std::int32_t m_ticks{ };   // the run's time; 0 without a run
		std::int32_t m_latest{ };  // the last moment a player can take over at

		// the runner's speed at each tick, in units a second, as the HUD's Speed shows it.
		std::vector< float > m_speeds;

		// the same as a graph's points (ui/elements/graph_element.h), at most max_curve, against the fastest it gets.
		std::string m_curve;

		// what happens in it, in order.
		std::vector< run_point_t > m_points;
	};

	inline constexpr std::size_t max_curve{ 280 };

	// final_ticks is the run's time; points are its find_points( ).
	run_timeline_t read_timeline( const recorded_partner::replay_demo_t& demo, std::int32_t final_ticks,
	                              std::vector< run_point_t > points );

	// the last thing that happened by then, and the first that happens after it; null for none.
	const run_point_t* point_by( const run_timeline_t& timeline, std::int32_t ticks ) noexcept;
	const run_point_t* point_after( const run_timeline_t& timeline, std::int32_t ticks ) noexcept;
}
