#pragma once

#include "carried_objects.h"
#include "clock_state.h"
#include "partner_body.h"
#include "presses.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// what a replay found of our game for its run: which of our entities are the run's (live_lookup.cpp), looked up as
// the level starts and after a savestate's load, or now and then.
namespace p2sr::recorded_partner {
	struct live_game_t {
		// they are looked up (Replay::look_up); a savestate's load keeps the movers' rests.
		bool m_looked_up{ };
		bool m_keep_rest{ };

		// one for each of the demo's links, laser strikes and uses: what a link's check found, our laser, and our gate of
		// a use that is one.
		std::vector< link_live_t > m_live;
		std::vector< watched_t >   m_lasers;
		std::vector< watched_t >   m_use_live;

		// ours of the recorded changes the partner goes past gates in and of the projectors (by m_gate_changes and
		// m_gates), and the entities of each door and moving part.
		std::vector< watched_t >       m_change_live;
		std::vector< watched_t >       m_gate_live;
		std::vector< std::int32_t >    m_gate_indices;
		std::vector< body_entities_t > m_gate_entities;

		// the light bridges, and the server tick they were last looked for; -1 look now.
		std::vector< std::int32_t > m_bridges;
		std::int32_t                m_bridges_looked{ -1 };

		// live_portal's, by slot and portal, and the server tick each was last looked for: one shared timer
		// starved the others.
		std::int32_t m_portals[ 2 ][ 2 ]{ { -2, -2 }, { -2, -2 } };
		std::int32_t m_portals_looked[ 2 ][ 2 ]{ { -1, -1 }, { -1, -1 } };

		// the trigger of the funnel the runner was last in, and the stretch it is of.
		std::int32_t m_funnel_ridden{ -1 };
		std::int32_t m_funnel_stretch{ -1 };

		// our cubes and balls (Replay::fall), and the server tick they were last looked for; -1 look now.
		std::array< seen_object_t, 32 > m_seen_objects{ };
		std::size_t                     m_seen_count{ };
		std::int32_t                    m_seen_looked{ -1 };
	};
}
