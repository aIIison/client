#pragma once

#include "demo_files/demo_gates.h"
#include "demos/demo_values.h"

#include <cstdint>
#include <string>
#include <vector>

// presses made together with the other player's (docs/recorded_partner.md, "Presses made together"):
// press_pairs finds them in the run, Replay::press_together plays them.
namespace p2sr::recorded_partner {
	struct replay_demo_t;

	// one of our movers watched. its start is seen by watching it: a use isn't an input, and its first
	// input may come when it is fully open.
	struct watched_t {
		std::int32_t m_index{ -2 };  // -2 before it is looked up, -1 for none of that name
		vector_t     m_rest{ };
		vector_t     m_rest_angle{ };
		bool         m_moving{ };
		std::int32_t m_moved{ -1 };  // our server tick it last started moving
	};

	// it moves once it is this far, in units or degrees, from where it was first seen.
	inline constexpr float moved_least{ 1.0f };

	// two movers are of one make when their moves are as long, within twin_slack ticks, and pressed together
	// when they opened within pair_window ticks of each other.
	inline constexpr std::int32_t twin_slack{ 4 };
	inline constexpr std::int32_t pair_window{ 30 };

	// both are watched from pair_watch ticks before the press until they moved together.
	inline constexpr std::int32_t pair_watch{ 120 };

	// its own is pressed again, press_gap ticks apart, when it didn't move press_late ticks after the run's did,
	// press_most times at most, and each time its twin moved later than the run's lead and pair_slack allow.
	inline constexpr std::int32_t press_late{ 4 };
	inline constexpr std::int32_t pair_slack{ 10 };
	inline constexpr std::int32_t press_most{ 3 };
	inline constexpr std::int32_t press_gap{ 10 };

	// twins opened together, at least one by this player's use: they must come as close together as in the run (Bridge
	// Testing's two end levers hold their state only while they swing). when the other player's was first in the run,
	// its press waits for theirs in our game (a press link, partner_links.h).
	struct press_pair_t {
		demos::gate_t m_own{ };
		demos::gate_t m_other{ };
		std::int32_t  m_use{ };     // the run's tick of its use
		bool          m_theirs{ };  // the other player pressed its twin

		// in our game.
		watched_t    m_own_mover{ };
		watched_t    m_other_mover{ };
		std::int32_t m_pressed_from{ -1 };  // the server tick it got to its use
		std::int32_t m_pressed_at{ -1 };    // and last pressed again
		std::int32_t m_presses{ };          // as it didn't move
		bool         m_done{ };             // they moved together, or it can't be pressed
	};

	// the run's tick of the use that opened gate, a mover; -1 when this player didn't.
	// a use up to use_lead ticks before it opened, its eye within use_reach and nearer it than any other
	// mover that started then.
	std::int32_t own_press( const replay_demo_t& demo, const demos::gate_t& gate ) noexcept;

	void press_pairs( const replay_demo_t& demo, std::vector< press_pair_t >& pairs );

	// neither is pressed in our game yet: what was found of ours, and where that rests, stays.
	void not_pressed( press_pair_t& pair ) noexcept;

	// the console line that opens our mover named name; false for a name the
	// line can't hold.
	bool press_command( const char* name, std::string& command );
}
