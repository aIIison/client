#pragma once

#include "map_io.h"

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

// a coop map's presses that need every robot's (docs/re/coop_presses.md): the
// buttons and levers whose logic goes on only once all of them are down, read
// from the map's outputs. on a loader thread, never per frame; the reading
// allocates.
namespace p2sr::demos {
	// ---- what sends an input, back along the relays ----

	// a map's outputs by the input they send.
	struct map_inputs_t {
		const map_io_t& m_io;
		// "<target>\n<input>", both lowercase: the outputs that send it.
		std::unordered_map< std::string, std::vector< std::size_t > > m_incoming;
		std::vector< std::size_t >                                    m_owner;  // each output's entity

		explicit map_inputs_t( const map_io_t& io );
	};

	// a source of an input: the first entity back along the relays that isn't
	// a relay (a trigger, a button), with what it fires and the delay along
	// the way.
	struct input_source_t {
		std::size_t m_entity{ };
		std::string m_output;
		float       m_delay{ };
		// what the entity at the end is sent (a branch's SetValue 1 or 0); a relay in between doesn't change it.
		std::string m_parameter;
	};

	// the sources of input to the entities named name.
	std::vector< input_source_t > input_sources( const map_inputs_t& inputs, const std::string& name, const char* input );

	bool is_class( const map_io_entity_t& entity, const char* name ) noexcept;
	// a trigger with a box.
	bool is_trigger( const map_io_entity_t& entity ) noexcept;

	// the entity's first output of that name; null when it fires none.
	const map_io_output_t* first_output( const map_io_t& io, const map_io_entity_t& entity, const char* output ) noexcept;

	// ---- the presses ----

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
	std::vector< press_group_t > press_groups( const map_inputs_t& inputs );
}
