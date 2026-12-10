#pragma once

#include "replay.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the per-map gate list (#966): what a map's demos don't show of its gates,
// shipped with the trigger sets as triggers/base/<map>.gates.json:
//   { "version": 1, "map": "mp_coop_laser_2", "gates": [
//       { "name": "airlock_1-door1", "label": "airlock door 1" },
//       { "name": "<a gate the demos show>", "skip": true },
//       { "name": "<an entity>", "kind": "door", "position": [ x, y, z ] },
//       { "name": "<an entity>", "input": "Press", "window": 30, "position": [ x, y, z ] } ] }
// a label names the gate in the waiting cue; skip drops the demos' gate of
// that name, so the partner doesn't wait there; a gate with a kind and a
// position is one the demos don't show: the partner waits before its path
// first comes near it until the entity gets its kind's opening input
// (opens). one with an input instead (its kind a door unless given) waits
// for that input on the entity: the player's half of something both robots
// do, like Fling Crushers' two buttons (#1000); with a window, in server
// ticks, only one that recent counts, as a timed button's press runs out.
// read once a map, when the partner's demo is taken.
namespace p2sr::recorded_partner {
	inline constexpr const char* map_gates_extension{ ".gates.json" };

	struct map_gate_t {
		std::string        m_name;  // the entity's, or a portal gate's ("blue portal 1")
		std::string        m_label;
		demos::gate_kind_t m_kind{ demos::gate_kind_t::door };
		vector_t           m_position{ };
		bool               m_skip{ };
		bool               m_add{ };  // kind and position given: a gate of its own
		std::string        m_input;   // the input that opens it, instead of its kind's
		std::int32_t       m_window{ };
	};

	// a list from its file's text; false, with why, for anything else.
	bool read_map_gates( const std::string& text, std::vector< map_gate_t >& gates, std::string& error );

	// the list's entry for a gate; null for none.
	const map_gate_t* map_gate( const std::vector< map_gate_t >& list, const char* name ) noexcept;

	// the run's holds with the list's: the holds at a skipped gate go, and
	// an added gate gets one where the run's path first comes near it.
	void apply_map_gates( const std::vector< map_gate_t >& list, const replay_demo_t& demo, std::vector< run_hold_t >& holds );

	// what the waiting cue says the partner waits for: the list's label, else
	// the gate's kind ("the exit door", "airlock door 1", "your portal").
	void wait_cue( const demos::gate_t& gate, const std::vector< map_gate_t >& list, char* text, std::size_t size );
}
