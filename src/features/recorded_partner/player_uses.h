#pragma once

#include "partner_relations.h"

#include <cstdint>
#include <vector>

// what the runner uses of the partner's things, in the run and in our game, and when they need another try with one
// that is gone (docs/recorded_partner.md, "The player's next try"). nothing but find_uses allocates.
namespace p2sr::recorded_partner {
	struct partner_outcome_t;
	struct replay_demo_t;

	// server ticks our runner has to be where the run's used a thing that is gone before the partner goes back for them:
	// after they tried it, died or fell back; without a sign of that; and after player_tries without one.
	inline constexpr std::int32_t need_tried{ 60 };
	inline constexpr std::int32_t need_waited{ 300 };
	inline constexpr std::int32_t need_rested{ 1800 };
	inline constexpr std::int32_t player_tries{ 2 };

	// the partner doesn't leave for them this many ticks before an act of its own.
	inline constexpr std::int32_t act_ahead{ 30 };

	// how often it is asked how far the runner is, in server ticks, and for how many of the run's ticks after a landing
	// theirs counts as that one.
	inline constexpr std::int32_t uses_every{ 10 };
	inline constexpr std::int32_t landing_ticks{ 60 };

	// one who stands lower than this under where the run's landed isn't up there: a crouched jump doesn't reach it.
	inline constexpr float landing_climb{ 56.0f };

	// a use of a thing the partner made, on the track's ticks.
	struct use_t {
		touch_t      m_touch;
		std::int32_t m_from;     // the run's runner had landed from the use before it, or began
		std::int32_t m_landing;  // and landed after it; their last tick when they never did
	};

	// what our runner has done about them. a savestate keeps it with the recovery it is part of.
	struct next_try_t {
		std::int32_t m_used_to{ -1 };  // the first tick of the last use they are done with; -1 none
		std::int32_t m_looked{ -1 };   // the server tick that was last asked on

		// about the next one, with those that share its landing.
		bool         m_touching{ };
		bool         m_touched{ };
		bool         m_respawned{ };  // they came back from a death, not looked at yet
		std::int32_t m_sign{ -1 };    // the track's tick they last tried it at; -1 they didn't
		std::int32_t m_since{ -1 };   // the server tick since which they need it and it is gone; -1 they don't
		std::int32_t m_tries{ };      // how often the partner went back for them without a sign of theirs since

		// where they wait: their last place on the ground, or where a flight had them come out of its reach.
		vector_t m_waits_at{ };
		bool     m_uses_it{ };  // in the air since they touched the thing

		// the track's tick they last died or fell back at, a sign for every use of what was made by then; -1 never.
		std::int32_t m_lost{ -1 };

		// our object that a press of the partner's (m_given; -1: none did) dropped for them, and whether it is lost.
		std::int32_t m_object{ -1 };
		std::int32_t m_given{ -1 };
		bool         m_gone{ };
	};

	// what the run's runner took out of a dropper that a press of the partner's set off, added to its touches.
	void add_given( const replay_demo_t& demo, std::vector< touch_t >& touches );

	// a demo's uses (m_uses), by their first tick, from its touches. allocates: the loader thread's.
	void find_uses( replay_demo_t& demo, const std::vector< touch_t >& touches,
	                const std::vector< bool >& runner_stands );

	// the first use after a tick; -1 for none.
	std::int32_t next_use( const replay_demo_t& demo, std::int32_t used_to ) noexcept;

	// the first tick of the last use the run's runner had landed from by a tick; -1 for none.
	std::int32_t done_by( const replay_demo_t& demo, std::int32_t tick ) noexcept;

	// how far our runner on the ground is with them, by where the run's was: on past those behind them, and back for one
	// who fell down again. where the run came by more than once, or never, it stays as it was.
	void follow_uses( const replay_demo_t& demo, const player_state_t& runner, std::int32_t track,
	                  next_try_t& next ) noexcept;

	// ours of the run's object of an entity falls.
	void drop_given( const replay_demo_t& demo, std::int32_t entity, std::int32_t ours, next_try_t& next ) noexcept;

	// one that they catch as it comes by went by without them: it lies at a place now, at a tick of the partner's track.
	bool not_caught( const touch_t& touch, std::int32_t track, const vector_t& place ) noexcept;

	// they take one of ours where they stand.
	void take_given( const replay_demo_t& demo, const player_state_t& runner, std::int32_t ours,
	                 next_try_t& next ) noexcept;

	// they stand where the run's took what they lost, and it never came by there again without that: they need another.
	void follow_gone( const replay_demo_t& demo, const player_state_t& runner, std::int32_t track,
	                  next_try_t& next ) noexcept;

	// they came back from a death at a place: one of their own, or one the run's runner died too.
	void follow_respawn( const replay_demo_t& demo, const vector_t& place, std::int32_t track, next_try_t& next ) noexcept;

	// one who hops, or hangs in a tube, still waits: only a flight that takes them away begins the wait anew.
	void follow_wait( const player_state_t& runner, next_try_t& next ) noexcept;

	// they stand where the run's was from its landing before a use to the use.
	bool waits_for( const replay_demo_t& demo, const use_t& use, const player_state_t& runner ) noexcept;

	// what they touched of a keep's thing was an earlier use of it, or they fell back since: its own use is still to come,
	// and they are on their way to it.
	bool uses_again( const replay_demo_t& demo, const next_try_t& next, const tie_t& tie, const tie_state_t& state,
	                 const player_state_t& runner ) noexcept;

	// the track goes back to a tick: a sign from later is none about what the partner makes from there on.
	void keep_signs_before( next_try_t& next, std::int32_t tick ) noexcept;

	// what an outcome of the run did still was so at a later tick of it: the portal stood there, or what was used was down.
	bool lasted( const replay_demo_t& demo, const partner_outcome_t& outcome, std::int32_t tick ) noexcept;

	// for how many server ticks they have to need a thing made at a tick of the track.
	std::int32_t need_ticks( const next_try_t& next, std::int32_t made ) noexcept;
}
