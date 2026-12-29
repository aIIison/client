#pragma once

#include "game_state.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// what the recording player did in a Portal 2 demo, for the HUD while it plays: the game has no player to read
// then, or in coop one with the viewer's own buttons. DemoValues::read( ) takes the demo, at( ) says how the
// player was at a tick.
namespace p2sr::demos {
	// the player at one packet. whether they stood on the ground isn't in a demo.
	struct demo_moment_t {
		std::int32_t m_tick;

		// the packet's, and the velocity worked out from the positions.
		vector_t m_position;
		vector_t m_velocity;
		vector_t m_angles;

		// from the user commands between the packets.
		std::uint32_t m_buttons;       // the last user command's button_* bits
		std::uint32_t m_buttons_seen;  // those of every command since the moment before

		// the last user command's tick_count before this packet: the server's tick its client had reached, so the
		// position is on the server's clock (docs/re/coop.md); 0 before any command.
		std::int32_t m_command_tick;

		// the step to this moment is a portal trip (the robot's own count of trips went up,
		// demos::robot_track_t::m_trips), however short.
		bool m_portal{ };
	};

	// a demo's moments, a packet each, in order. empty for a file that isn't one; one cut short holds what was read
	// before the end.
	void read_moments( const std::uint8_t* bytes, std::size_t size, std::vector< demo_moment_t >& moments );

	// the moments of the demo that plays.
	class DemoValues {
	public:
		// reads the whole file: once per demo played, never per frame.
		void read( const std::string& path );

		// the player at the demo's tick, each press since the last call included; m_known false without a moment
		// there.
		player_state_t at( std::int32_t tick ) noexcept;

	private:
		std::vector< demo_moment_t > m_moments;
		std::size_t                  m_last{ };  // the moment the last call read
	};
}
