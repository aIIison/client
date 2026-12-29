#pragma once

#include "fullgame/run_history.h"
#include "run_id.h"

#include <cstdint>
#include <map>

// a fullgame run as the messages of one demo tell it (run_messages.h), for a check of it. plain data.
namespace p2sr::demos::stamp {
	// where a run is. a level's end alone changes nothing: it goes on, or waits, in the next one.
	enum class run_state_t : std::uint8_t {
		goes_on,
		waits,  // the level isn't one of the run's: its time stands still
		finished,
		reset,
	};

	struct told_run_t {
		run_id_t     m_id{ };
		std::int32_t m_offset{ };  // the time its start gave it

		// the visits this demo has, by their number from 1, and how many the run had by its last message about them.
		std::map< std::uint32_t, fullgame::visit_t > m_visits;
		std::uint32_t                                m_count{ };

		// where it was last.
		run_state_t  m_state{ };
		std::int32_t m_ticks{ };
	};
}
