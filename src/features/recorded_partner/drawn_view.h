#pragma once

#include "bridge/bridge_logic.h"
#include "game_state.h"

#include <cstdint>

// what a replay keeps of its player's view and of a shot that waits, from one call to the next.
namespace p2sr::recorded_partner {
	struct drawn_view_t {
		// the server tick it last moved on from, by how many ticks, and the seconds since.
		std::int32_t m_tick{ -1 };
		std::int32_t m_step{ 1 };
		float        m_since{ };

		// the idle one: the run's where it stands, the one while standing, and the ticks left easing back.
		vector_t     m_idle_run{ };
		vector_t     m_idle_now{ };
		bool         m_idling{ };
		std::int32_t m_idle_easing{ };
	};

	// a shot waiting for the other player to be through its pair (going_into).
	struct waiting_shot_t {
		std::int32_t     m_from{ -1 };  // the run's tick of its command
		player_command_t m_command{ };
		std::int32_t     m_fire{ -1 };     // the run's tick it is fired at; -1 still waiting
		std::int32_t     m_decided{ -1 };  // the one last decided for: a batch's older commands come again
	};
}
