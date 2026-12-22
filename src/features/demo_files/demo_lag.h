#pragma once

#include "demo_positions.h"
#include "demo_usercmds.h"
#include "demos/demo_values.h"

#include <cstdint>
#include <vector>

// how late the run's server ran the recording player's commands. A
// command's tick_count is the server tick its client made it for, but a coop
// guest's server only has it a round trip later; the host's runs on its own
// tick. docs/re/coop.md ("A guest's commands run a round trip late") has the
// measurements. Each packet a demo got says the newest command the server
// had by then (server_tick_t::m_acknowledged): one that came in as soon as it
// could ran that many ticks after its tick_count. The fewest within a second
// is how late a command arrives without waiting on the network; their median
// over the run is the demo's lag.
namespace p2sr::demos {
	// the most a command is taken to run late: half a second.
	inline constexpr std::int32_t max_command_lag{ 30 };
	// the server ticks each sample of the fewest covers: a second.
	inline constexpr std::int32_t lag_window{ 60 };

	// the ticks after their tick_count the server ran the recording player's
	// commands (slot 0): 0 for a host's demo, -1 when no packet says which of
	// them the server had. commands as read_usercmds gives them, ticks as
	// read_server_ticks does.
	std::int32_t command_lag( const std::vector< demo_usercmd_t >& commands,
	                          const std::vector< server_tick_t >&  ticks );

	// a guest's moments on the ticks their packets show (server tick S shows
	// what ran up to S - 1), where its client's clock ran off the server's: a
	// late packet's stood 5 ticks late (Bridge Fling's orange at 1012). moments
	// and ticks as read_moments and read_server_ticks give them.
	void take_server_ticks( std::vector< demo_moment_t >& moments, const std::vector< server_tick_t >& ticks );

	// the first packet whose server had a command, by its number: the command ran
	// from the tick of the packet before it on, and before its own. the end
	// without a packet on both sides.
	std::vector< server_tick_t >::const_iterator packet_after( const std::vector< server_tick_t >& ticks,
	                                                           std::int32_t                        number ) noexcept;

	// the first packet that has what a packet of that server tick has. the end
	// without a packet on both sides.
	std::vector< server_tick_t >::const_iterator packet_showing( const std::vector< server_tick_t >& ticks,
	                                                             std::int32_t                        server ) noexcept;

	// the server tick by which the player was where they made a command, by its
	// number: as far between the packets around it as the commands the server
	// had by each. command_lag is one figure for the run; a late one ran later.
	// -1 without a packet on both sides.
	std::int32_t ran_tick( const std::vector< server_tick_t >& ticks, std::int32_t number ) noexcept;
}
