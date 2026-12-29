#pragma once

#include "fullgame/fullgame_categories.h"
#include "store.h"

#include <cstdint>
#include <string>
#include <vector>

// a fullgame run as its timer counted it, visit by visit, and the rules it was counted by. the demos carry both, so a
// verifier can add the run up again. plain data.
namespace p2sr::fullgame {
	// why a visit's time stopped.
	enum class visit_end_t : std::uint8_t {
		level_over,
		transition,  // a coop level's end video began
		chamber,     // challenge mode came on in it
		run_over,    // the run ended in it
	};

	// one stay on one of the run's maps, from where its level counts to its end. a reload of the map is another one.
	struct visit_t {
		char          m_map[ max_store_map ]{ };
		visit_end_t   m_end{ };
		std::uint32_t m_time_here{ };  // 1 the first time the run is on this map
		std::uint32_t m_split{ };      // the split it is part of, from 0

		// the ticks it added: the level's own, the paused ones the rules count, and the rest since the visit before (loads
		// and the menu where they count, or what a coop host's count put right).
		std::int32_t m_ticks{ };
		std::int32_t m_paused{ };
		std::int32_t m_adjusted{ };
		std::int32_t m_total{ };  // the run's time after it
	};

	// the start's time and the visits add up to the run's time, but for what a reset or a load after them counted.
	struct run_history_t {
		std::int32_t           m_offset{ };  // the run's time when its start rule fired
		std::vector< visit_t > m_visits;
		std::uint32_t          m_splits{ };   // the splits that ended, also the ones the timer has no room for
		std::int32_t           m_paused{ };   // the paused ticks of all visits
		const char*            m_over{ "" };  // what ended the run
	};

	// a visit is over: its map, end, split, ticks and total are given, the rest is worked out from the visits before it.
	// paused: the ticks of pauses the whole run counted so far.
	void add_visit( run_history_t& history, visit_t visit, std::int32_t paused );

	// what a run is timed by.
	struct run_rules_t {
		const category_t*     m_category{ };  // null: no run
		const start_choice_t* m_start{ };
		chapter_setup_t       m_setup{ };
		bool                  m_chapter_splits{ };
		bool                  m_loads_count{ };
		bool                  m_coop_levels{ };  // a level counts from its resume to its transition
		bool                  m_followed{ };     // a coop host's client counts it, by its own settings

		bool operator==( const run_rules_t& other ) const noexcept;
	};

	// one rule after the other, "; " between them: "category sp; revision 1; single player; ...".
	std::string rules_text( const run_rules_t& rules );
}
