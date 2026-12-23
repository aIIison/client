#pragma once

#include "replay.h"

#include <cstdint>
#include <vector>

// a guest's presses on the ticks its server ran them on: time_presses moves them there, once at the load.
// the demo's lag is one figure for the run, and its client's clock skips ticks and goes back over others.
namespace p2sr::recorded_partner {
	// keeps one command for each tick, the one demos::usercmd_at plays, and puts every press, in the order they
	// were sent, on the tick it ran on. a host's stay as they are.
	// a shot is timed by its portal, a use by what it did, both as the host's demo saw them, a jump by its own
	// path; any other by its packets (demos::ran_tick), which can be a tick or two off.
	// partner is its robot's track, with the ground the host's demo saw (demos::take_grounds).
	void time_presses( replay_demo_t& demo, const demos::robot_track_t& partner );

	// the run's tick a command ran on: none sooner than its own, but for one
	// that a packet of then already had (it shows what ran before its tick).
	std::int32_t ran_on( const replay_demo_t& demo, const demos::demo_usercmd_t& command ) noexcept;

	// the buttons' changes the host's demo of the run saw, which has every tick: a
	// guest's demo has them only on its packets, up to 5 ticks later.
	void take_presses( replay_demo_t& demo, std::vector< demos::press_change_t > seen );
}
