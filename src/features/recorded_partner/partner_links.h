#pragma once

#include "demo_files/demo_gates.h"
#include "demo_files/demo_robot_track.h"
#include "demo_files/map_io.h"
#include "demos/demo_values.h"
#include "run_lookup.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// a partner track's links (docs/recorded_partner.md, "Links"): where the partner waits for what the
// runner made and its body can't see. build_links finds them once, on the loader thread; Replay plays them.
namespace p2sr::recorded_partner {
	struct partner_outcome_t;
	struct replay_demo_t;

	// a link is looked at in our game from this many ticks before its block tick.
	inline constexpr std::int32_t ramp_ticks{ 30 };
	// a link's lag at most, in ticks: a door's swing.
	inline constexpr std::int32_t settle_cap{ 60 };
	// loitering: the partner's place stays this near its place at the block
	// tick (a hull's width).
	inline constexpr float loiter_reach{ 32.0f };
	// a runner this near (plus hull_half) its recorded place has got that
	// far on its path (the wait before a sprayer press).
	inline constexpr float path_reach{ 64.0f };
	// a link blocked this many server ticks (10 s) says what it waits for.
	inline constexpr std::int32_t cue_after{ 600 };

	// -- a link --

	enum class link_kind_t : std::uint8_t {
		portal,  // 1: one portal of the runner's, before the press that sends gel into it
		gate,    // 3: a fizzler or projector the runner switched
		press,   // 7: the partner's part of a press that needs every robot's
		object,  // 8: what the runner brought
		gel,     // 11: gel under a move of the partner's
	};

	// one link: the runner made it, the partner uses it. what they use of the partner's is a tie
	// (partner_relations.h). on the track's ticks: its block tick is the last safe moment before it.
	struct link_t {
		link_kind_t  m_kind;
		std::int32_t m_made;    // p: the production was complete
		std::int32_t m_used;    // c
		std::int32_t m_block;   // b
		std::int32_t m_loiter;  // the first tick of the loitering before b; b when there is none
		std::int32_t m_lag;     // server ticks the live event must be old before b may play

		// a portal link's portal, a gate link's gate (in m_gates[ 0 ]), a press with
		// the runner's mover (twin levers); and what hears a press group's press, or the name of an object out of a
		// dropper.
		demos::gate_t m_gates[ 2 ];
		char          m_target[ 96 ];

		// the place the runner's distance is taken from (their next button of a press, an object's
		// place), and that distance in the recording (-1 when not used).
		vector_t m_place;
		float    m_reach;
		// an object link's: as near as the run's was when the partner set out for it, and whether the run's runner had
		// let go of it by then. if so, one of ours that is still in the runner's hands isn't there yet.
		float m_near;
		bool  m_let_go;

		// a gel link's: the gel its move needs (gel_move_t).
		std::int32_t m_power;
		// and the sprayer that brought it (m_name empty: none found); m_gates then hold
		// the runner's pair its stream went through (empty: none of the runner's).
		demos::gate_t m_source;
	};

	// the partner uses a button of a group that needs every robot's, and presses another while that one still counts. in
	// our game the first may have run out by then: it is used again before the second (undone_work.cpp). on the track's
	// ticks.
	struct press_span_t {
		std::int32_t m_first;  // their outcomes' ticks
		std::int32_t m_second;
		std::int32_t m_lasts;  // for how many ticks the first counts
		std::int32_t m_block;  // the last safe moment before the second
	};

	// the link's kind as a word: portal, gate, press, object, gel.
	const char* link_kind_name( link_kind_t kind ) noexcept;

	// -- finding them --

	// a track's links (m_links) by m_block and its m_press_spans, from its demo, after build_body. allocates: the loader's.
	// without the map's entities (io) no kinds 1, 3, 5, 7 and 11; without the runner's robot track no kinds 5
	// and 7, and kind 3 without the runner's presses; without the partner's own no gel.
	void build_links( replay_demo_t& demo, const demos::map_io_t* io, const demos::robot_track_t* runner,
	                  const demos::robot_track_t* partner = nullptr );

	// the block tick before limit: the last grounded tick t of the partner's
	// moments with lo <= t < limit, where lo is one past the partner's last
	// outcome before limit, and at least the run's start. -1 for none.
	std::int32_t block_tick( const replay_demo_t& demo, std::int32_t limit ) noexcept;

	// -- gel under a move (gel_links.cpp) --

	// a move of a robot that only gel makes (kind 11): its first tick, the
	// robot's feet on the gel, and which gel.
	struct gel_move_t {
		std::int32_t m_tick;
		vector_t     m_place;
		std::int32_t m_power;
	};

	// a robot's gel moves after from, whatever the map: the motion of its own demo's
	// moments and its robot track alone says it. allocates: the loader thread's.
	void gel_moves( const std::vector< demos::demo_moment_t >& moments, const demos::robot_track_t& track,
	                const demos::map_io_t& io, std::int32_t from, std::vector< gel_move_t >& out );
}
