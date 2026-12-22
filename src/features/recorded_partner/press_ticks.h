#pragma once

#include "replay.h"

namespace p2sr::recorded_partner {
	// a guest's commands ran on its server some ticks off their own: the demo's
	// lag is one figure for the run, and its client's clock skips ticks and goes
	// back over others. at the load, one command is kept for each tick, the one
	// demos::usercmd_at plays, and every press, in the order they were sent, goes
	// on the tick it ran on. a host's stay as they are.
	// - a shot, with its view: a portal is there from the tick after its shot on,
	//   and the host's demo has every tick, so a press between the packets around
	//   its portal ran the tick before it. the gun fires again while the key is
	//   held (Lasers' orange, down at 651, its portal at 670): that shot
	//   is a press of its own.
	// - a use: what it does shows in the host's demo the tick after the command
	//   that did it: a button goes down, a lever moves, an object is picked up or
	//   let go. that is the press or, with the key held, a later one that names what
	//   is used; the name can also come after the use (Tbeam Drill's blue, pressed at
	//   782, named at 784). the one nearest that tick is taken.
	// - any other shot or use by its packets (demos::ran_tick), which can be a
	//   tick or two off: Vertical Flings' orange 748 ran on 750, not 749, from
	//   where it missed.
	// - a jump that took it off the ground, by its own demo: the first tick its
	//   path is off it. on its own tick the partner was often still landing, so
	//   the press did nothing, and the game, which leaves the crouch key out only
	//   after a jump, crouched it in the air (Vertical Flings' orange, pressed at
	//   632 and off the ground at 634: crouched from 661 to 763, its shot of 750
	//   missed).
	// partner is its robot's track, with the ground the host's demo saw
	// (demos::take_grounds).
	void time_presses( replay_demo_t& demo, const demos::robot_track_t& partner );

	// the run's tick a command ran on: none sooner than its own, but for one
	// that a packet of then already had (it shows what ran before its tick).
	std::int32_t ran_on( const replay_demo_t& demo, const demos::demo_usercmd_t& command ) noexcept;

	// the buttons' changes the host's demo of the run saw, which has every tick: a
	// guest's demo has them only on its packets, up to 5 ticks later.
	void take_presses( replay_demo_t& demo, std::vector< demos::press_change_t > seen );
}
