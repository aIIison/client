#pragma once

#include "demos/demo_commands.h"
#include "demo_files/demo_gates.h"
#include "demo_files/demo_positions.h"
#include "demo_files/demo_presses.h"
#include "demo_files/map_io.h"
#include "triggers/triggers.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// judges a demo's entity and portal rules by the engine's event queue (docs/re/demo_entity_rules.md): the map's outputs
// (demo_files/map_io.h) say what sends an input, the demo when. a sender the demo doesn't show (a script, a counter, a
// cube, the coop partner) can't be judged. on the run reader's thread, never per frame.
namespace p2sr::boards {
	enum class judgement_t : std::uint8_t {
		judged,    // the demo shows when it fires
		skipped,   // a flags or end rule that only stops the run: the boards have its time
		unjudged,  // nothing in a demo shows it
	};

	// each rule of set's judgement, in the set's order, for map (null: no
	// map file, so only positions judge). coop: a coop run's demo.
	void judge_rules( const demos::map_io_t* map, const triggers::trigger_set_t& set, bool coop,
	                  std::vector< judgement_t >& judged );

	// whether the splits of the rules judged are right: every rule that
	// starts, pauses or resumes the run is judged, and the unjudged ones
	// only split (their splits are missing, the others stay right).
	bool judged_enough( const triggers::trigger_set_t& set, const std::vector< judgement_t >& judged ) noexcept;

	// the names of the unjudged rules, "Door, Exit"; "" for none.
	std::string unjudged_names( const triggers::trigger_set_t& set, const std::vector< judgement_t >& judged );

	// what a demo shows, on the positions' ticks.
	struct demo_shows_t {
		const std::vector< demos::demo_position_t >* m_positions;  // the run's, the recording player's feet
		const std::vector< demos::press_change_t >*  m_presses;
		const std::vector< demos::gate_change_t >*   m_gates;

		// a single player demo's server ticks, which put the presses' and
		// gates' ticks on the demo's; empty in coop, whose positions are on
		// the server's clock already.
		const std::vector< demos::server_tick_t >* m_server_ticks;
		bool                                       m_coop;

		// the demo's commands, on the positions' ticks; null: no movie is judged.
		const std::vector< demos::console_command_t >* m_commands{ };
	};

	// the judged rules' events (their inputs, and the portals placed), in
	// tick order, for triggers::replay_splits.
	void rule_events( const demos::map_io_t& map, const triggers::trigger_set_t& set,
	                  const std::vector< judgement_t >& judged, const demo_shows_t& shows,
	                  std::vector< triggers::replay_event_t >& events );

	// a demo file's bytes, its map, and the folder the map's file is under (demos::map_file; null or "": positions
	// only judge).
	struct judged_demo_t {
		const std::uint8_t* m_bytes;
		std::size_t         m_size;
		const char*         m_map;
		const char*         m_game_root;
	};

	// all of the above for one demo: each rule's judgement and the judged rules' events, on the demo's positions
	// (read_positions, or the run's part of them).
	void demo_rule_events( const judged_demo_t& demo, const std::vector< demos::demo_position_t >& positions,
	                       const triggers::trigger_set_t& set, std::vector< judgement_t >& judged,
	                       std::vector< triggers::replay_event_t >& events );
}
