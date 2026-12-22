#pragma once

#include "map_io.h"

#include <cstddef>
#include <string>
#include <vector>

// a coop map's presses that need every robot's (docs/re/coop_presses.md): the
// buttons and levers whose logic goes on only once all of them are down, read
// from the map's outputs. on a loader thread, never per frame; the reading
// allocates.
namespace p2sr::demos {
	// one of a group's buttons or levers.
	struct map_press_t {
		std::string m_entity;  // its name, or its class when it has none
		vector_t    m_position{ };
		std::string m_hears;     // the entity its press reaches: the group's logic, or the branch a listener watches
		float       m_lasts{ };  // seconds the press counts; 0 while it is held
	};

	struct press_group_t {
		std::size_t                m_entity{ };  // the logic that waits, in m_entities
		std::vector< map_press_t > m_presses;    // two or more
	};

	// the map's press groups, in the order of their logic:
	// - a logic_coop_manager both of whose states presses set;
	// - a logic_branch_listener whose every logic_branch a press sets to 1;
	// - a math_counter that presses add to,
	// each of whose presses is taken back after a time or when it is let go.
	std::vector< press_group_t > press_groups( const map_io_t& io );
}
