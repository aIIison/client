#pragma once

namespace p2sr::recorded_partner {
	// what a run that plays does now besides its inputs, for the demos.
	struct doings_t {
		const char* m_timing{ "off" };  // "exact" or "adaptive" while it plays
		bool        m_undamaged{ };     // our game can't hurt its robot
		bool        m_recovers{ };      // it may go back in its run
		bool        m_goes_back{ };     // and does

		// the objects it keeps on the run's path: in its hands, let go, and falling by themselves.
		bool m_carried{ };
		bool m_released{ };
		bool m_falling{ };

		bool m_outcomes{ };     // a press, a pickup or a portal our game missed is done for it
		bool m_keeps_clear{ };  // it is put beside the other player, not into them
		bool m_own_view{ };     // its view goes with the run's mouse
	};
}
