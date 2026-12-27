#pragma once

#include "bridge/bridge_logic.h"
#include "partner_body.h"
#include "portal_spots.h"

#include <cstdint>

// how a partner off its run gets back to a tick of it (docs/recorded_partner.md, "Recoveries"): it fades out, is put
// there unseen and fades in. its clock goes back only once it is there, so a savestate under way holds a plain fall.
namespace p2sr::recorded_partner {
	// server ticks: a fade either way, how long it is unseen at its new place so the client doesn't draw it sliding
	// there, and how long it waits for the runner to leave that place.
	inline constexpr std::int32_t fade_ticks{ 18 };
	inline constexpr std::int32_t unseen_ticks{ 6 };
	inline constexpr std::int32_t room_ticks{ 60 };

	// how often a way goes on to an earlier tick, when the one it came for is no place to go on from any more.
	inline constexpr std::int32_t most_moves{ 2 };

	enum class way_phase_t : std::uint8_t {
		none,       // it isn't on its way
		fades_out,  // where it fell
		unseen,     // put at its target
		waits,      // unseen there, until the runner has left the place
		fades_in,
		rests,  // seen there, off its run: its tries are used up for now
	};

	struct way_back_t {
		way_phase_t  m_phase{ way_phase_t::none };
		std::int32_t m_since{ -1 };   // the server tick the phase began on
		std::int32_t m_target{ -1 };  // the run's tick it gets back to
		std::int32_t m_moves{ };
		vector_t     m_at{ };       // where it is held: where it fell, then the run's place, or beside the runner
		bool         m_hidden{ };   // it was faded out, and not in again
		bool         m_to_rest{ };  // it rests there instead of playing on

		// on its way for the runner's next try: their use it is for (m_uses), or -1, and where it was: they may make it
		// without it, and then it turns back to that tick, place and view.
		std::int32_t m_use{ -1 };
		bool         m_turned{ };
		std::int32_t m_left_tick{ -1 };
		vector_t     m_left{ };
		vector_t     m_left_view{ };

		// it does an act of its run again (go_for_work): the tick it goes back to for that at the latest, or -1, and the
		// one its tries are counted at.
		std::int32_t m_redo{ -1 };
		std::int32_t m_redo_goal{ -1 };
		bool         m_lost{ };  // for an object that was lost, not for what it stands at

		// they are done with what it went back for, and it goes on to about where it left (catch_up).
		bool m_ahead{ };

		// as its rest began: what was missing, and both players' portals. for its own work also as it set off.
		body_reason_t m_missing{ };
		live_pair_t   m_portals[ 2 ]{ };
	};

	// since the client started, for the owner to tell a new one: how often it set off, tried again after a fall, and
	// went for the runner.
	struct way_counts_t {
		std::uint32_t m_set_off{ };
		std::uint32_t m_tries{ };
		std::uint32_t m_for_player{ };
	};
}
