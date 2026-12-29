#pragma once

#include "partner_body.h"
#include "player_uses.h"

#include <cstddef>
#include <cstdint>

// what a replay keeps for going back in its run (docs/recorded_partner.md, "Recoveries"): its track goes back to an
// earlier tick while our game goes on, and what is so there already isn't done a second time.
namespace p2sr::recorded_partner {
	struct partner_held_t;
	struct press_span_t;

	// for how many of the run's ticks it keeps which buttons it left out: a batch's older commands are asked for after
	// its newest.
	inline constexpr std::size_t kept_ticks{ 16 };

	// the shots and uses of the run that aren't made again: each button is left out until the run lets go of it.
	struct done_buttons_t {
		std::uint32_t m_buttons{ };
		std::int32_t  m_decided{ -1 };          // the run's tick last decided for
		std::uint32_t m_kept[ kept_ticks ]{ };  // what was left out on the ticks up to it
	};

	// -- getting up after its own fall --

	// server ticks: how long it lies still first, so it is seen to miss, and the most since it was released (goo, a
	// funnel or a loop may never let it rest).
	inline constexpr std::int32_t settle_ticks{ 30 };
	inline constexpr std::int32_t fall_most{ 180 };

	// its tries at one thing: the first ones from the same place, the others each one act of its own further back.
	// then it rests this long, or until something changes, and tries once more.
	inline constexpr std::int32_t tries_in_place{ 2 };
	inline constexpr std::int32_t most_tries{ 4 };
	inline constexpr std::int32_t rest_ticks{ 1800 };

	// falls this near each other in its run, in ticks, are at the same thing: a floor or a bridge goes a little
	// earlier or later each time.
	inline constexpr std::int32_t goal_reach{ 6 };

	// the longest a robot that died in the run took to respawn, in ticks.
	inline constexpr std::int32_t respawn_most{ 600 };

	// the tick its run had it at the respawn: there at once, from wherever it died. the death's when it isn't seen.
	std::int32_t respawn_after( const replay_demo_t& demo, std::int32_t death ) noexcept;

	// it is dead in its run at a tick, up to the respawn: that isn't a fall, and it goes on through it.
	bool dead_at( const replay_demo_t& demo, std::int32_t tick ) noexcept;

	// the first tick of its run it may go back to from a later one: where it began, or came back from its last death.
	std::int32_t first_floor( const replay_demo_t& demo, std::int32_t goal ) noexcept;

	// its last fall: the run's tick it was released at, and two server ticks, -1 until counted.
	struct own_fall_t {
		std::int32_t  m_tick{ -1 };
		std::int32_t  m_since{ -1 };        // it was released
		std::int32_t  m_still_since{ -1 };  // it lies still
		bool          m_looked{ };          // at what was missing then
		body_reason_t m_missing{ };
		bool          m_waits{ };   // for what a late runner is still to bring
		bool          m_misses{ };  // the test's: it doesn't take its jump up again
		loose_body_t  m_body;       // where it is
	};

	// its tries at getting past one place of its run: the tick it fell at there.
	struct goal_tries_t {
		std::int32_t m_tick;
		std::int32_t m_tries;
	};

	// server ticks the object it carries is gone before it goes back for the next one, and how many of the run's it still
	// had it for when that counts as lost: a run ends its cubes in fizzlers too.
	inline constexpr std::int32_t lost_ticks{ 30 };

	// what it carries that is gone: the number of the carry (m_held), and the server tick that was seen on.
	struct lost_object_t {
		std::int32_t m_held{ -1 };
		std::int32_t m_since{ -1 };
	};

	// an act of its run it does again: the tick its tries are counted at, the act's, and the tick it goes back to at the
	// latest.
	struct redo_t {
		std::int32_t m_goal;
		std::int32_t m_act;
		std::int32_t m_wanted;
	};

	// a button that comes up by itself, pressed by its outcome, moved what its run needs next after a tick.
	bool timed_for( const replay_demo_t& demo, const partner_outcome_t& outcome, std::int32_t tick ) noexcept;

	// the first of a group's two presses counts no more in our game at a server tick.
	bool ran_out( const replay_demo_t& demo, const press_span_t& span, std::int32_t server_tick ) noexcept;

	// a carry that is done again, from before what comes first of it.
	redo_t redo_carry( const partner_held_t& held ) noexcept;

	// the pair of portals an item goes by, or comes out of; null for none, or one not known.
	struct needed_pair_t {
		const demos::gate_t* m_entry;
		const demos::gate_t* m_exit;
	};
	needed_pair_t pair_of( const replay_demo_t& demo, const body_item_t& item ) noexcept;

	// what of its path its body stands for: a pair that isn't there, its own or the runner's, or something else.
	struct stood_for_t {
		const body_item_t* m_item;  // null when it isn't known, or is a door
		bool               m_own_pair;
		bool               m_runners;
	};

	// as many of our objects the runner had last are known.
	inline constexpr std::size_t most_runners{ 8 };

	// more places than this, before it got past the furthest, share the last one's.
	inline constexpr std::size_t most_goals{ 4 };

	struct recovery_t {
		std::int32_t   m_target{ -1 };      // the run's tick it was asked to go back to, on the next server tick; -1 none
		std::int32_t   m_redo_until{ -1 };  // the last tick of the run it plays a second time; -1 never went back
		std::int32_t   m_said_until{ -1 };  // the last one whose pings and deaths were played: the newest command is ahead
		bool           m_end_told{ };       // its run's end was said (follow_t::ended)
		done_buttons_t m_done;

		own_fall_t   m_fall;
		goal_tries_t m_goals[ most_goals ]{ };
		std::size_t  m_goal_count{ };
		bool         m_unrested{ };  // its last try came instead of a rest, as something had changed

		// the furthest tick it left for the runner, until its track is there again, the first tick of the last use it left
		// for, and since when it stands before that for nobody (catch_up); -1 none.
		std::int32_t m_left_tick{ -1 };
		std::int32_t m_left_use{ -1 };
		std::int32_t m_idle_since{ -1 };

		// it set off for the runner after its run's end, from there, and isn't back yet.
		bool     m_off_end{ };
		vector_t m_end_at{ };

		lost_object_t m_lost;
		std::int32_t  m_runners[ most_runners ]{ -1, -1, -1, -1, -1, -1, -1, -1 };  // our objects, newest first
		std::int32_t  m_let_go{ -1 };                                               // the one it put down as it left the middle of a carry, until it is back; -1 none

		// the server tick since which it stands for something that no tie or link is about; -1 it doesn't.
		std::int32_t m_alone_since{ -1 };

		next_try_t m_next;        // the runner's
		bool       m_by_test{ };  // the test drive asked for it (put_back): an Exact run goes back too
	};

	// its tries at the place of a fall, counted from none for a new one.
	std::int32_t& tries_at( recovery_t& recovery, std::int32_t tick ) noexcept;

	// one of the run's buttons in our game, and the animation it rests in.
	struct button_rest_t {
		std::int32_t m_entity{ -1 };  // the run's index
		std::int32_t m_index{ -1 };   // and ours; -1 none
		std::int64_t m_rest{ };
		bool         m_known{ };   // false: its animation can't be read
		bool         m_forced{ };  // the game pressed it for the player (PressIn), and nothing let go of it since
	};
}
