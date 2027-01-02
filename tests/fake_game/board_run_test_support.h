#pragma once

#include "boards/boards.h"
#include "client.h"
#include "run/timer.h"
#include "store.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// runs on the boards, as the boards have them once every answer came, for the tests of what measures against one.
namespace p2sr::tests {
	struct known_run_t {
		const char*                        m_name;  // "you" for the player's own
		std::int32_t                       m_ticks;
		std::vector< split_t >             m_splits{ };
		std::vector< timer::path_point_t > m_path{ };  // where it went, for one without splits
		bool                               m_demo{ true };
	};

	// the boards are on, and the chamber's board has these runs, the WR first. nothing is asked over the network.
	void set_board_runs( Client& client, const char* map, const std::vector< known_run_t >& runs );

	// the demo of the run at this place is there for the ghost, or still downloads without a path.
	void set_ghost_demo( Client& client, const char* map, std::size_t place, const std::string& path );

	// whether the run at this place is the last one that the timer, or the ghost, asked the boards for.
	bool timer_asked_for( Client& client, const char* map, std::size_t place );
	bool ghost_asked_for( Client& client, const char* map, std::size_t place );
}
