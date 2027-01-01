#pragma once

#include <cstddef>
#include <cstdint>

// how far a replay has played its run, from one tick to the next: its lists, and the commands its player was given.
namespace p2sr::recorded_partner {
	struct played_run_t {
		// each list: the next one, and the run's tick it was played to.
		std::size_t  m_next_signal{ };
		std::int32_t m_signal_tick{ -1 };
		std::size_t  m_next_drop{ };
		std::int32_t m_drop_tick{ -1 };
		std::size_t  m_next_outcome{ };
		std::int32_t m_outcome_tick{ -1 };

		// the commands: the run's tick of the newest one the player was given; the newest run tick whose recorded
		// one it was given, once, and the server tick that was for; the server tick of the newest asked for.
		std::int32_t m_command_tick{ -1 };
		std::int32_t m_given_tick{ -1 };
		std::int32_t m_given_server{ -1 };
		std::int32_t m_newest_server{ -1 };

		// where it stands, how long the way into a crouch or out of one that it has begun still takes, in milliseconds;
		// -1 for none.
		std::int64_t m_crouch_left{ -1 };
	};
}
