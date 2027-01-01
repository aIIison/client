#pragma once

#include "game_state.h"
#include "partner_links.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// the ties (docs/recorded_partner.md, "Ties"): what the runner's touches of the partner's things ask of the
// partner's clock. build_relations finds them once, on the loader thread; the rest plays them every server tick.
namespace p2sr::recorded_partner {
	// -- what the runner touches --

	// a hit: the runner's box this near the thing's, in units, and its speed
	// toward it, in units a second, dropping by this much or more.
	inline constexpr float hit_reach{ 8.0f };
	inline constexpr float bump_loss{ 100.0f };
	// the runner's moments a hit is read from are at most this many ticks
	// apart (a guest's packets come every 3 or 4). touches of one thing this
	// near each other are one.
	inline constexpr std::int32_t hit_gap{ 4 };

	// a thing the partner makes or ends.
	enum class thing_kind_t : std::uint8_t {
		portals,  // its pair, or the runner's own when the partner's portal is placed over one of the two
		bridge,   // out of either
		funnel,   // out of either
		gate,     // that it holds open, or opens for a time
		body,     // its own
		object,   // that it holds or let go of
	};

	// the runner's use of a thing, on the track's ticks.
	struct touch_t {
		thing_kind_t m_kind;
		bool         m_hit;    // against it, not on, in or through it
		bool         m_timed;  // a gate's: it closes by itself at m_end. an object's: caught as it came by
		bool         m_given;  // an object's: out of a dropper that the partner set off (add_given, player_uses.h)
		std::int32_t m_first;  // k
		std::int32_t m_last;   // k_end

		// the partner's act that made it, for its body the tick it came there; -1 not known, or the runner made it (its
		// own pair: the gates' owner)
		std::int32_t m_made;
		std::int32_t m_end;  // the partner's act that ended it, or its own end (m_timed); -1 never

		// what its live test needs: the pair's gates (a bridge's or funnel's
		// source portal second), or the gate with its volume; the object's
		// entity; and where the partner was at k.
		demos::gate_t m_gates[ 2 ];
		volume_t      m_volume;
		std::int32_t  m_entity;
		vector_t      m_place;
	};

	// -- a tie --

	// keep: the partner doesn't end the thing before the runner has used it. sync: it acts as far into the runner's
	// flight as the run's partner did. ready: it goes once the runner is where the run's was at some tick from m_block
	// to the touch, for what a keep or a sync has no tick to stand on.
	enum class tie_kind_t : std::uint8_t {
		keep,
		sync,
		ready,
		beside,  // one of the two pushed itself along the other from there on: it doesn't go on alone
	};

	struct tie_t {
		tie_kind_t m_kind;
		touch_t    m_touch;
		// b: where the partner stands; a sync's first such tick.
		std::int32_t m_block;
		// what it stands before: e of a keep, the touch of a sync, the act of a ready. a beside's own m_block.
		std::int32_t m_end;
		// a sync's a_R: the run's runner's last tick on the ground before the touch; -1 for the rest.
		std::int32_t m_takeoff;
		// the run's runner's first tick on the ground after the touch; -1 never.
		std::int32_t m_landing;
		// a keep's of portals: the runner's trips through them up to b; 0 for the rest.
		std::int32_t m_uses;
		// a ready's: how many ticks the runner may be late for it.
		std::int32_t m_slack;
	};

	// the last tick of the track a tie may hold the partner on.
	inline std::int32_t last_held( const tie_t& tie ) noexcept {
		return tie.m_kind == tie_kind_t::sync ? tie.m_end : tie.m_block;
	}

	// the thing's kind as a word: portals, bridge, funnel, gate, body, object.
	const char* thing_kind_name( thing_kind_t kind ) noexcept;
	// the tie's: keep, sync, ready, beside.
	const char* tie_kind_name( tie_kind_t kind ) noexcept;

	// -- finding them --

	// a touch without a tie: the partner had nothing to wait for, or never
	// stood before its act.
	struct untied_t {
		touch_t     m_touch;
		const char* m_why;
	};

	// demo's ties (m_ties), by m_block, and the runner's uses of what the partner made (m_uses, player_uses.h), from what
	// it holds after build_body, the map's entities (null: no gates) and both robots' tracks. untied, when given, gets
	// the touches without one and why. allocates: the loader thread's.
	void build_relations( replay_demo_t& demo, const demos::map_io_t* io, const demos::robot_track_t& runner,
	                      const demos::robot_track_t& partner, std::vector< untied_t >* untied = nullptr );

	// -- the ties, played --
	// no game in here: the clock and the unit tests run the same code. nothing
	// allocates.

	// how far ahead on the run's way a tie looks for where the runner is, in
	// ticks: half a second.
	inline constexpr std::int32_t along_ahead{ 30 };

	// what our runner has done about a tie.
	struct tie_state_t {
		// through its portals.
		std::int32_t m_trips{ };
		// u: the track's tick they are at on the run's way: a sync's flight, or a keep's thing; -1 not on it.
		std::int32_t m_along{ -1 };
		bool         m_touching{ };  // its thing, now
		bool         m_touched{ };   // and ever
		bool         m_there{ };     // a keep's pair is up

		// it holds nothing: they did without the thing, or the game doesn't tell their touch.
		bool m_over{ };

		// how often they began to touch it; and a keep's: that wasn't the use it is for (uses_again, player_uses.h).
		std::int32_t m_starts{ };
		bool         m_again{ };
	};

	// the runner's own pair of portals, which the partner's shot takes down, or
	// what comes out of it.
	bool of_runner( const replay_demo_t& demo, const touch_t& touch ) noexcept;
	// the tick of the track its thing is there from: made by the partner, or by the runner.
	std::int32_t there_from( const replay_demo_t& demo, const touch_t& touch ) noexcept;

	// each server tick, for each tie: where the runner is, and whether they touch its
	// thing now. a touch only counts once the partner's track is at the thing's making.
	void follow_tie( const replay_demo_t& demo, const tie_t& tie, const player_state_t& runner, bool touching,
	                 tie_state_t& state ) noexcept;

	// the tie doesn't let the partner go from a tick of its track, on the ground there.
	bool tie_holds( const replay_demo_t& demo, const tie_t& tie, const player_state_t& runner, std::int32_t tick,
	                std::int32_t behind, const tie_state_t& state ) noexcept;
	// the first tie (in m_ties) that holds the partner on a tick of its track; -1 for
	// none, or in the air.
	std::int32_t standing_tie( const replay_demo_t& demo, const player_state_t& runner, std::int32_t tick,
	                           std::int32_t behind, const std::vector< tie_state_t >& states ) noexcept;
}
