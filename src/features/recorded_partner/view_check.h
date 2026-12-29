#pragma once

#include "replay.h"

#include <cstdint>

// how a player's view followed its run's recorded view: check_view takes a sample a tick, print_view_check
// says it on the console.
namespace p2sr::recorded_partner {
	// the run ticks a view check also compares against, either side, to find
	// a lag: a view this many ticks late or early shows as closer there.
	inline constexpr std::int32_t view_check_lags{ 4 };

	struct view_check_t {
		std::uint32_t m_samples;
		double        m_apart[ 2 * view_check_lags + 1 ];  // the sum of view_apart, at each lag
		float         m_most;                              // the most apart at the same tick

		// the sums of the signed differences at the same tick: a constant offset.
		double m_pitch;
		double m_yaw;
	};

	// one sample: angles (pitch, yaw) against the run's view at a run tick
	// (with its fraction).
	void check_view( view_check_t& check, const replay_demo_t& demo, const vector_t& angles, double tick ) noexcept;

	// one console line: the name and what was checked, the mean and most
	// apart, the offsets, and the lag that came closest.
	void print_view_check( const char* name, const char* what, const view_check_t& check );
}
