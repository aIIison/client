#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// how late the run's server ran the recording player's commands (#912). A
// command's tick_count is the tick its client made it on; a coop guest's
// client keeps its clock on the server ticks it has seen, so the server runs
// the command a round trip later. The host's run on their own tick.
// docs/re/coop.md ("A guest's commands run a round trip late") has the
// measurements. The demo shows it at each standing jump: the jump's tick_count,
// and the player's upward speed in the packets after it, which says the tick
// the jump left the ground on the server.
namespace p2sr::demos {
	// a jump's speed in the first packet after the tick it left the ground on,
	// and what each tick takes off it (sv_gravity 600 at 60 ticks a second).
	inline constexpr float jump_speed{ 222.4f };
	inline constexpr float gravity{ 600.0f };
	// the most a command is taken to run late: half a second.
	inline constexpr std::int32_t max_command_lag{ 30 };

	// one standing jump: the tick_count of the command that pressed it, and
	// a packet after it: its server tick and the player's upward speed then.
	struct jump_sample_t {
		std::int32_t m_pressed;
		std::int32_t m_server_tick;
		float        m_speed;
	};

	// the ticks a jump ran late, or -1 when the sample doesn't fit a standing
	// jump that left the ground on one tick.
	std::int32_t jump_lag( const jump_sample_t& jump, float tick_interval ) noexcept;

	// the median of the jumps' lags; -1 without one that fits. reorders jumps.
	std::int32_t median_lag( std::vector< jump_sample_t >& jumps, float tick_interval );

	// the ticks the run's server ran the recording player's commands after
	// their tick_count (0 for a host's demo); -1 when the demo has no standing
	// jump to tell, or isn't a coop demo that can be read. Reads the whole
	// file: once per demo, never per frame.
	std::int32_t command_lag( const std::uint8_t* bytes, std::size_t size );
}
