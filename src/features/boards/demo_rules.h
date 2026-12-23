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

// a demo's split rules on entity inputs and portals, judged from what the
// demo shows: the map's outputs (demo_files/map_io.h) say what sends a
// rule's input, and the demo has when that happened. what a demo shows is
// where its player stood (a trigger's box touched), its named buttons going
// down and up (demo_presses.h), the portals placed (demo_gates.h, and so a
// portal detector's box reached) and the movies the server had the player
// play (demo_commands.h: a logic_playmovie's input). an
// input sent from anything else (a script, a counter, a cube on a trigger)
// can't be judged, nor can one with any sender that can't. in coop the
// demo has one player's positions, so a trigger the partner may touch
// can't be judged either. the rules follow the engine's event queue
// (docs/re/demo_entity_rules.md). on the run reader's thread, never per
// frame.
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

	// all of the above for one demo file's bytes, of map, with the map's file
	// under game_root (demos::map_file; null or "": positions only judge):
	// each rule's judgement and the judged rules' events, on the demo's
	// positions (read_positions, or the run's part of them).
	void demo_rule_events( const std::uint8_t* bytes, std::size_t size,
	                       const std::vector< demos::demo_position_t >& positions, const triggers::trigger_set_t& set,
	                       const char* map, const char* game_root, std::vector< judgement_t >& judged,
	                       std::vector< triggers::replay_event_t >& events );
}
