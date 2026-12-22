#pragma once

#include "demo_positions.h"
#include "demos/demo_values.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the run's own clock and the recording player's crouch in a Portal 2 demo,
// from the entities in its packets (demo_entities.h): the challenge
// mode timer is the first player's m_StatsThisLevel.fNumSecondsTaken, which
// the board's time is read from (docs/re/coop.md), and whether the recording
// player was crouched. docs/re/demo_playback.md ("The run's own timer and
// crouch in a demo") has what each holds.
namespace p2sr::demos {
	// one packet's: the server's tick (its NET_Tick, wherever the packet has
	// it), the timer's seconds by then (-1 when the packet doesn't have the
	// first player's: a guest's demo has it seldom) and the recording
	// player's state: crouched (m_bDucked, or FL_DUCKING in its flags), on
	// the ground, and in the air from a jump of theirs (m_InAirState).
	struct runner_state_t {
		std::int32_t m_tick;
		float        m_seconds;
		bool         m_ducked;
		bool         m_grounded;
		bool         m_jumped{ };
	};

	// every packet's, in tick order; false for a demo whose packets can't
	// be read to the end (states then holds what was read).
	bool read_runner( const std::uint8_t* bytes, std::size_t size, std::vector< runner_state_t >& states );

	// the server's tick the run's timer last started on: the packet where its
	// seconds last went back, or the first that has them, less the ticks
	// (of interval seconds) they had counted by then. -1 without any.
	std::int32_t timer_start_tick( const std::vector< runner_state_t >& states, float interval ) noexcept;
	// the server's tick of the last packet that has the timer; -1 without any.
	std::int32_t timer_last_tick( const std::vector< runner_state_t >& states ) noexcept;

	// the demo's tick its run started on: the timer's start
	// (timer_start_tick) on the demo's ticks, by the first packet (ticks,
	// demo_positions.h) with the server's tick from then on. a single player
	// demo starts a few ticks after the timer and ends a few after the
	// finish, so its length and the run's time don't place the run to the
	// tick; its timer does. the start may be before the demo's first tick.
	// false without the timer.
	bool run_start_tick( const std::vector< runner_state_t >& states, const std::vector< server_tick_t >& ticks,
	                     float interval, std::int32_t& tick ) noexcept;

	// a coop run's demo on the run's own clock. A coop demo's
	// own ticks drift from the server's while the run plays (the game waits
	// now and then), and it ends some ticks after the finish, so counting
	// the run's time back from its end put the run 15 to 40 ticks early
	// (docs/re/ghost.md, "Where a coop run sits in its demo"). Each position
	// is placed instead at the tick after the last command before its
	// packet (demo_moment_t::m_command_tick): the packet's server tick on a
	// host, the client's tick on a guest, the ticks the player's own timer
	// counts. the run starts at the tick its timer did (timer_start_tick:
	// the host's demo has the timer in every packet, the guest's now and
	// then), else final_ticks before the last packet's tick. -1 without
	// either.
	std::int32_t coop_run_start( const std::vector< runner_state_t >& states,
	                             const std::vector< demo_moment_t >& moments, std::int32_t final_ticks ) noexcept;
	// the moments from start on as positions on the run's clock: the first
	// at start (a demo that starts later waits at its first, as keep_run_from).
	// all of them for a start below 0; none for a start after the demo.
	void coop_positions( const std::vector< demo_moment_t >& moments, std::int32_t start,
	                     std::vector< demo_position_t >& positions );

	// a run's demo's positions on the run's own timeline: a coop demo (it
	// names its player's robot: recorded_robot) on its commands' ticks from
	// the run's start (coop_positions); a single player one from its timer's
	// start (keep_run_from) when by_timer and the demo has it, else placed by
	// final_ticks (keep_run); a coop one without its timer by final_ticks
	// too. false as read_positions. reads the whole demo: never per frame.
	bool read_run_positions( const std::uint8_t* bytes, std::size_t size, bool by_timer, std::int32_t final_ticks,
	                         std::vector< demo_position_t >& positions );
	bool read_run_positions_file( const std::string& path, bool by_timer, std::int32_t final_ticks,
	                              std::vector< demo_position_t >& positions );

	// the state at a server tick: the last packet's at or before it; null
	// before the first.
	const runner_state_t* runner_at( const std::vector< runner_state_t >& states, std::int32_t tick ) noexcept;
}
