#pragma once

#include "demo_positions.h"
#include "demos/demo_values.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// a run on its own clock in a Portal 2 demo: the challenge mode timer that the board's time is read from, the
// recording player's crouch, and the run's positions (read_run_positions). docs/re/demo_playback.md ("The run's own
// timer and crouch in a demo") has what each holds.
namespace p2sr::demos {
	// -- each packet's state --

	// how far apart a coop demo's packets are, in ticks, unless the run lagged.
	inline constexpr std::int32_t packet_ticks{ 3 };

	struct runner_state_t {
		// the server's: the packet's NET_Tick, wherever the packet has it.
		std::int32_t m_tick;

		// the timer's by then (the first player's fNumSecondsTaken); -1
		// without it, as in most of a guest's packets.
		float m_seconds;

		// the recording player's: crouched (m_bDucked, or FL_DUCKING in its
		// flags), on the ground, and in the air from a jump of theirs (m_InAirState).
		bool m_ducked;
		bool m_grounded;
		bool m_jumped{ };

		// and how fast they went (m_vecVelocity), in units a second.
		vector_t m_velocity{ };

		// on their way into a crouch or out of one (m_bDucking).
		bool m_ducking{ };
	};

	// every packet's, in tick order; false for a demo whose packets can't
	// be read to the end (states then holds what was read).
	bool read_runner( const std::uint8_t* bytes, std::size_t size, std::vector< runner_state_t >& states );

	// the state at a server tick: the last packet's at or before it; null
	// before the first.
	const runner_state_t* runner_at( const std::vector< runner_state_t >& states, std::int32_t tick ) noexcept;

	// -- where the run starts --

	// the server's tick the run's timer last started on: the packet where its
	// seconds last went back, or the first that has them, less the ticks
	// (of interval seconds) they had counted by then. -1 without any.
	std::int32_t timer_start_tick( const std::vector< runner_state_t >& states, float interval ) noexcept;

	// the server's tick of the last packet that has the timer; -1 without any.
	std::int32_t timer_last_tick( const std::vector< runner_state_t >& states ) noexcept;

	// the demo's tick a single player run started on, by the first packet (ticks, demo_positions.h) from the timer's
	// start on; it may be before the demo's first tick. false without the timer. the demo starts a few ticks after the
	// timer and ends a few after the finish, so its length and the run's time don't place the run to the tick.
	bool run_start_tick( const std::vector< runner_state_t >& states, const std::vector< server_tick_t >& ticks,
	                     float interval, std::int32_t& tick ) noexcept;

	// the run's tick a coop run started on: the one its timer did (a host's demo has it in every packet, a guest's now
	// and then), else final_ticks before the last packet's tick, 15 to 40 ticks early (docs/re/ghost.md, "Where a
	// coop run sits in its demo"). -1 without either.
	std::int32_t coop_run_start( const std::vector< runner_state_t >& states,
	                             const std::vector< demo_moment_t >& moments, std::int32_t final_ticks ) noexcept;

	// -- the run's positions --

	// the moments from start on as positions on the run's clock, the first at start (as keep_run_from): all of them for
	// a start below 0, none for one after the demo. each is at the tick after the last command before its packet
	// (demo_moment_t::m_command_tick): the server's on a host, and on a guest after take_server_ticks (demo_lag.h).
	void coop_positions( const std::vector< demo_moment_t >& moments, std::int32_t start,
	                     std::vector< demo_position_t >& positions );

	// how the player stood at each of a single player demo's positions: crouched, and in the air. the demo's own ticks
	// aren't the server's, so its packets (ticks) say which state belongs to which.
	void take_stances( const std::vector< runner_state_t >& states, const std::vector< server_tick_t >& ticks,
	                   std::vector< demo_position_t >& positions ) noexcept;

	// a run's demo's positions on the run's own timeline: a coop demo (it names its player's robot) by coop_positions,
	// a single player one from its timer's start (keep_run_from) when by_timer. without the timer, final_ticks place
	// either (keep_run). false as read_positions. reads the whole demo: never per frame.
	bool read_run_positions( const std::uint8_t* bytes, std::size_t size, bool by_timer, std::int32_t final_ticks,
	                         std::vector< demo_position_t >& positions );
	bool read_run_positions_file( const std::string& path, bool by_timer, std::int32_t final_ticks,
	                              std::vector< demo_position_t >& positions );
}
