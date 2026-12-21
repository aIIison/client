#pragma once

#include "partner_links.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// the runner's touches of the partner's things, and what each asks of the
// partner's clock (#1562, docs/partner-body-plan.md, Rule 5): found once, from
// the recording of both robots, on the loader thread. nothing plays the ties
// yet, and nothing here runs per frame.
namespace p2sr::recorded_partner {
	// a hit: the runner's box this near the thing's, in units, and its speed
	// toward it, in units a second, dropping by this much or more.
	inline constexpr float hit_reach{ 8.0f };
	inline constexpr float bump_loss{ 100.0f };
	// the runner's moments a hit is read from are at most this many ticks
	// apart (a guest's packets come every 3 or 4). touches of one thing this
	// near each other are one.
	inline constexpr std::int32_t hit_gap{ 4 };

	// a thing the partner makes or ends: its portal pair, or the runner's own
	// when the partner's portal is placed over one of the two; a bridge or
	// funnel out of either; a gate it holds open; its body; an object it
	// holds or let go of.
	enum class thing_kind_t : std::uint8_t {
		portals,
		bridge,
		funnel,
		gate,
		body,
		object,
	};

	// the runner's use of a thing, on the track's ticks.
	struct touch_t {
		thing_kind_t m_kind;
		bool         m_hit;    // against it, not on, in or through it
		std::int32_t m_first;  // k
		std::int32_t m_last;   // k_end
		std::int32_t m_made;   // the partner's act that made it, for its body the tick it came there; -1 not known, or the runner made it (its own pair: the gates' owner)
		std::int32_t m_end;    // the partner's act that ended it; -1 never
		// what its live test needs: the pair's gates (a bridge's or funnel's
		// source portal second), or the gate with its volume; the object's
		// entity; and where the partner was at k.
		demos::gate_t m_gates[ 2 ];
		volume_t      m_volume;
		std::int32_t  m_entity;
		vector_t      m_place;
	};

	// keep: the partner doesn't end the thing before the runner has used it.
	// sync: it acts as far into the runner's flight as the run's partner did.
	// ready: it goes once the runner is where the run's was at some tick from
	// m_block to the touch: before it throws an object, or before it jumps to
	// do in the air what a keep or a sync has no tick to stand on for.
	enum class tie_kind_t : std::uint8_t {
		keep,
		sync,
		ready,
	};

	struct tie_t {
		tie_kind_t   m_kind;
		touch_t      m_touch;
		std::int32_t m_block;          // b: where the partner stands; a sync's first such tick
		std::int32_t m_end;            // what it stands before: e of a keep, the touch of a sync, the act of a ready
		std::int32_t m_takeoff;        // a sync's a_R: the run's runner's last tick on the ground before the touch; -1 for the rest
		std::int32_t m_landing;        // the run's runner's first tick on the ground after k; -1 never
		vector_t     m_landing_place;  // and where
		std::int32_t m_uses;           // a keep's of portals: the runner's trips through them up to b; 0 for the rest
	};

	// a touch without a tie: the partner had nothing to wait for, or never
	// stood before its act.
	struct untied_t {
		touch_t     m_touch;
		const char* m_why;
	};

	// demo's ties (m_ties), by m_block, from its moments, on-ground ticks (so
	// after build_body), gates, carriers, bridges, outcomes, presses, held and
	// taken objects, the map's entities (null: no gates) and both robots'
	// tracks. untied, when given, gets the touches without one and why.
	// allocates: the loader thread's.
	void build_relations( replay_demo_t& demo, const demos::map_io_t* io, const demos::robot_track_t& runner, const demos::robot_track_t& partner,
	                      std::vector< untied_t >* untied = nullptr );

	// the thing's kind as a word: portals, bridge, funnel, gate, body, object.
	const char* thing_kind_name( thing_kind_t kind ) noexcept;
	// the tie's: keep, sync, ready.
	const char* tie_kind_name( tie_kind_t kind ) noexcept;
}
