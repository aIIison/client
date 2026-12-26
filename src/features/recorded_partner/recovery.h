#pragma once

#include <cstddef>
#include <cstdint>

// what a replay keeps for going back in its run (docs/recorded_partner.md, "Recoveries"): its track goes back to an
// earlier tick while our game goes on, and what is so there already isn't done a second time.
namespace p2sr::recorded_partner {
	// for how many of the run's ticks it keeps which buttons it left out: a batch's older commands are asked for after
	// its newest.
	inline constexpr std::size_t kept_ticks{ 16 };

	// the shots and uses of the run that aren't made again: each button is left out until the run lets go of it.
	struct done_buttons_t {
		std::uint32_t m_buttons{ };
		std::int32_t  m_decided{ -1 };          // the run's tick last decided for
		std::uint32_t m_kept[ kept_ticks ]{ };  // what was left out on the ticks up to it
	};

	struct recovery_t {
		std::int32_t   m_target{ -1 };      // the run's tick it was asked to go back to, on the next server tick; -1 none
		std::int32_t   m_redo_until{ -1 };  // the last tick of the run it plays a second time; -1 never went back
		std::int32_t   m_said_until{ -1 };  // the last one whose pings and deaths were played: the newest command is ahead
		bool           m_end_told{ };       // its run's end was said (follow_t::ended)
		done_buttons_t m_done;
	};

	// one of the run's buttons in our game, and the animation it rests in.
	struct button_rest_t {
		std::int32_t m_entity{ -1 };  // the run's index
		std::int32_t m_index{ -1 };   // and ours; -1 none
		std::int64_t m_rest{ };
		bool         m_known{ };   // false: its animation can't be read
		bool         m_forced{ };  // the game pressed it for the player (PressIn), and nothing let go of it since
	};
}
