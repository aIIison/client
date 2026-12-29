#pragma once

#include "replay.h"

#include <cstdint>
#include <vector>

// a guest's presses on the ticks its server ran them on, and its views as its server had them, once at the load.
// the demo's lag is one figure for the run, and its client's clock skips ticks and goes back over others.
namespace p2sr::recorded_partner {
	// keeps one command for each tick, the one demos::usercmd_at plays, and puts every press on the tick it ran on: a
	// shot by its portal, a use by what it did, a jump by its own path, any other by its packets, which can be a tick
	// or two off. a host's stay as they are. partner is its robot's track with its grounds.
	void time_presses( replay_demo_t& demo, const demos::robot_track_t& partner );

	// the first commands a guest's player made past a portal can still have the view from before it: its client sent them
	// before it knew. the server turned them as the portal did, and so are they here. after mark_trips and time_presses.
	void turn_views( replay_demo_t& demo ) noexcept;

	// the run's tick a command ran on: none sooner than its own, but for one
	// that a packet of then already had (it shows what ran before its tick).
	std::int32_t ran_on( const replay_demo_t& demo, const demos::demo_usercmd_t& command ) noexcept;

	// the buttons' changes the host's demo of the run saw, which has every tick: a
	// guest's demo has them only on its packets, up to 5 ticks later.
	void take_presses( replay_demo_t& demo, std::vector< demos::press_change_t > seen );
}
