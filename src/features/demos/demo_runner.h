#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// the run's own clock and the recording player's crouch in a Portal 2 demo
// (#916), from the entities in its packets (demo_entities.h): the challenge
// mode timer is the first player's m_StatsThisLevel.fNumSecondsTaken, which
// the board's time is read from (docs/re/coop.md), and whether the recording
// player was crouched. docs/re/demo_playback.md ("The run's own timer and
// crouch in a demo") has what each holds.
namespace p2sr::demos {
	// one packet's: the server's tick (its NET_Tick, wherever the packet has
	// it), the timer's seconds by then (-1 when the packet doesn't have the
	// first player's: a guest's demo has it seldom) and the recording
	// player's state: crouched (m_bDucked, or FL_DUCKING in its flags) and on
	// the ground.
	struct runner_state_t {
		std::int32_t m_tick;
		float        m_seconds;
		bool         m_ducked;
		bool         m_grounded;
	};

	// every packet's, in tick order; false for a demo whose packets can't
	// be read to the end (states then holds what was read).
	bool read_runner( const std::uint8_t* bytes, std::size_t size, std::vector< runner_state_t >& states );

	// the server's tick the run's timer last started on: the packet where its
	// seconds last went back, or the first that has them, less the ticks
	// (of interval seconds) they had counted by then. -1 without any.
	std::int32_t timer_start_tick( const std::vector< runner_state_t >& states, float interval ) noexcept;

	// the state at a server tick: the last packet's at or before it; null
	// before the first.
	const runner_state_t* runner_at( const std::vector< runner_state_t >& states, std::int32_t tick ) noexcept;
}
