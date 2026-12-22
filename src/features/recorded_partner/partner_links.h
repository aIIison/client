#pragma once

#include "demos/demo_gates.h"
#include "demos/demo_robot_track.h"
#include "demos/demo_values.h"
#include "demos/map_io.h"
#include "meetings/meetings.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

// a partner track's links (#1496, docs/recorded-partner-plan.md, "The design:
// adaptive timing", "Links"): the moments where, in the recording, one robot
// used something the other one made. each has one block tick, the last safe
// moment before the partner would use the thing or take away what the runner
// still needs. found once, offline, from the recording of both robots, on the
// loader thread; Replay plays them (AT3). nothing here runs per frame.
namespace p2sr::recorded_partner {
	struct partner_outcome_t;
	struct replay_demo_t;

	// faster than the game lets a player move (sv_maxvelocity on each axis): a
	// portal, not a speed.
	inline constexpr float fastest{ 6100.0f };
	// a standing player's half width and height around its feet.
	inline constexpr float hull_half{ 16.0f };
	inline constexpr float hull_height{ 72.0f };
	// an unfree link slows the partner to a stop over this many ticks.
	inline constexpr std::int32_t ramp_ticks{ 30 };
	// a gate or join wait's lag at most, in ticks: a door's swing.
	inline constexpr std::int32_t settle_cap{ 60 };
	// loitering: the partner's place stays this near its place at the block
	// tick (a hull's width).
	inline constexpr float loiter_reach{ 32.0f };
	// a runner this near (plus hull_half) its recorded place has got that
	// far on its path (the wait before a sprayer press, #1531).
	inline constexpr float path_reach{ 64.0f };
	// a link blocked this many server ticks (10 s) says what it waits for.
	inline constexpr std::int32_t cue_after{ 600 };
	// how far an input is followed back to its buttons and triggers.
	inline constexpr int max_depth{ 8 };
	// an unnamed button of the map is a press or an outcome this near.
	inline constexpr float button_reach{ 32.0f };

	enum class link_kind_t : std::uint8_t {
		portal,   // 1, 2: through the other robot's portals
		gate,     // 3, 4, 5: a door, fizzler or mover
		join,     // 6: a meeting point
		press,    // 7: the partner's part of a press that needs every robot's
		object,   // 8: what the runner brought
		contact,  // 9: one robot on the other, or a touch in the air
		carrier,  // 10: a bridge or funnel out of the other robot's portals
		gel,      // 11: gel under a move of the partner's
	};

	// wait: the runner made it, the partner uses it. hold: the partner made
	// it, the runner uses it, and the partner would end it. ready: the
	// partner makes something that ends by itself.
	enum class link_side_t : std::uint8_t {
		wait,
		hold,
		ready,
	};

	// the place a gate is met in: its map box (m_box, m_mins and m_maxs in
	// the world) when the map's entity of that name is a brush, else the
	// ball of gate_reach around m_center.
	struct volume_t {
		bool     m_box;
		vector_t m_mins;
		vector_t m_maxs;
		vector_t m_center;
	};

	// a standing hull at feet meets the volume.
	bool meets( const volume_t& volume, const vector_t& feet ) noexcept;

	// a step from one place at a tick to another at a later tick faster
	// than fastest: a portal trip.
	bool trip( std::int32_t from_tick, const vector_t& from, std::int32_t to_tick, const vector_t& to ) noexcept;

	// one link, on the track's ticks.
	struct link_t {
		link_kind_t  m_kind;
		link_side_t  m_side;
		std::int32_t m_made;    // p: the production was complete
		std::int32_t m_used;    // c for a wait; the runner's first use k for a hold or ready
		std::int32_t m_end;     // e: the partner ends its production (hold); -1 for the rest
		std::int32_t m_block;   // b; -1 committed
		std::int32_t m_loiter;  // the first tick of the loitering before b; b when there is none
		std::int32_t m_lag;     // server ticks the live event must be old before b may play
		std::int32_t m_uses;    // a portal hold's: the runner's trips through the pair up to b that free it (AT7)
		// what its check needs: a portal link's entry and exit, a gate link's
		// gate (in m_gates[ 0 ]), a press with the runner's mover (twin
		// levers), an object's place; the join's index into m_meetings
		// (-1 for the rest); what hears a press group's press; the place the
		// runner's distance is taken from (the gate of a ready, the runner's
		// next button of a press, the recording's runner at c of a contact)
		// and that distance in the recording (-1 when not used).
		demos::gate_t m_gates[ 2 ];
		std::int32_t  m_meeting;
		char          m_target[ 96 ];
		vector_t      m_place;
		float         m_reach;
		volume_t      m_volume;  // a gate link's gate's (kinds 3, 4, 5)
		bool          m_funnel;  // a carrier's: a funnel, not a bridge
		std::int32_t  m_power;   // a gel link's: the gel its move needs (gel_move_t)
		// a gel link's source: the sprayer that brought the gel (m_name empty:
		// none found); m_gates then hold the runner's pair its stream went
		// through (empty: none of the runner's).
		demos::gate_t m_source;
	};

	// the engine's paint powers (EngineBridge::paint_at): the gel a move needs.
	inline constexpr std::int32_t bounce_gel{ 0 };
	inline constexpr std::int32_t speed_gel{ 2 };

	// a move of a robot that only gel makes (kind 11): its first tick, the
	// robot's feet on the gel, and which gel.
	struct gel_move_t {
		std::int32_t m_tick;
		vector_t     m_place;
		std::int32_t m_power;
	};

	// a robot's gel moves after from, read from the motion of its own
	// demo's moments and its robot track (docs/recorded-partner-plan.md,
	// kind 11), whatever the map: the motion alone says it.
	// - speed: six or more moments in a row standing (not on a robot, no
	//   funnel) faster across than gel_speed and not slower than the
	//   slowest of its last three;
	// - bounce: a rise bounce_gain faster than the fastest of the last
	//   gel_look ticks, then flying up; no jump key, portal trip, funnel,
	//   trigger_catapult or trigger_push box, or robot under it. the
	//   fastest before, not the last, because a robot standing up in the
	//   air drops its feet 18 units for one moment; the flight after,
	//   because a step up a ledge rises a moment on the ground.
	// shortcut: a wall bounce (sideways) isn't found, no demo had one to measure; add a
	// rule when a chamber's partner waits on one.
	// allocates: the loader thread's.
	void gel_moves( const std::vector< demos::demo_moment_t >& moments, const demos::robot_track_t& track, const demos::map_io_t& io, std::int32_t from,
	                std::vector< gel_move_t >& out );

	// the link's kind as a word: portal, gate, join, press, object, contact, carrier, gel.
	const char* link_kind_name( link_kind_t kind ) noexcept;
	// its side as a word: wait, hold, ready.
	const char* link_side_name( link_side_t side ) noexcept;

	// a moment of a track (an index into moments) where it stands or lands:
	// its velocity's z (moment_velocity) is within standing_speed of 0, or
	// the moment before falls and this one doesn't (a bunny hop's landing
	// between two moments).
	bool grounded( const std::vector< demos::demo_moment_t >& moments, std::size_t index ) noexcept;

	// the block tick before limit: the last grounded tick t of the partner's
	// moments with lo <= t < limit, where lo is one past the partner's last
	// outcome before limit, and at least from and the run's start. -1 for
	// none: the link is committed.
	std::int32_t block_tick( const replay_demo_t& demo, std::int32_t limit, std::int32_t from = std::numeric_limits< std::int32_t >::min( ) ) noexcept;

	// a track's links (m_links), from its demo (moments, gates, carriers,
	// outcomes, presses, held, taken and m_meetings, so after build_track), the map's
	// entities (null: no kinds 3, 4, 5, 7 and 11), the runner's robot track
	// (null: no kinds 2, 4, 5, 7, 9; kind 3 without the runner's presses) and
	// the partner's own (its ground entity for kinds 9 and 11; null: no contact
	// with the partner on the runner or in the air, and no gel), and the
	// runner as the partner's own demo saw it (null: runner is that), for the
	// runner's place under the partner from the packets its ground came in.
	// gel links only in a map with an info_paint_sprayer. sorted by m_block,
	// committed links by m_used. the meetings aren't read: the caller drops them
	// with the meeting points (#1553). allocates: the loader thread's.
	void build_links( replay_demo_t& demo, const meetings::meetings_t* meetings, const demos::map_io_t* io, const demos::robot_track_t* runner,
	                  const demos::robot_track_t* partner = nullptr, const demos::robot_track_t* seen = nullptr );

	// ---- shared with the partner's clock and its relations (partner_clock.cpp, partner_relations.cpp) ----

	// owner's portal up at tick nearest to at, within gate_reach; null for none.
	const demos::gate_t* portal_near( const std::vector< demos::gate_t >& gates, std::int32_t owner, std::int32_t tick, const vector_t& at ) noexcept;
	// an entity's gate of a kind, open at a tick; null for none.
	const demos::gate_t* gate_of( const std::vector< demos::gate_t >& gates, demos::gate_kind_t kind, std::int32_t entity, std::int32_t tick ) noexcept;
	// the other portal of a portal's owner, open at a tick; null for none.
	const demos::gate_t* paired( const std::vector< demos::gate_t >& gates, const demos::gate_t& one, std::int32_t tick ) noexcept;
	// the robot's moment at or before tick, null before the first or in a gap
	// of the track (max_moment_gap).
	const demos::track_moment_t* moment_at( const std::vector< demos::track_moment_t >& moments, std::int32_t tick ) noexcept;
	// the partner's press of a button that did what the demo has at tick: the
	// command of the last one in [tick - outcome_early - shot_span, tick];
	// tick - outcome_early without one.
	std::int32_t press_act( const replay_demo_t& demo, std::uint32_t button, std::int32_t tick ) noexcept;
	// its shot that placed or ended a portal at tick (AT7: a hold's limit is
	// the act that ends what it holds, not the demo's tick a packet later).
	std::int32_t shot_act( const replay_demo_t& demo, const demos::gate_t& portal, std::int32_t tick ) noexcept;
	// the tick the partner let go of a floor button it pressed; -1 when it
	// never did, or the button came up some other way.
	std::int32_t held_until( const replay_demo_t& demo, const partner_outcome_t& press ) noexcept;
	// the earlier close at or after k of a pair, the gate that closes then; null for none.
	const demos::gate_t* closing( const demos::gate_t* entry, const demos::gate_t* exit, std::int32_t k ) noexcept;
	// a gate a robot can wait at: a door, fizzler, mover or projector.
	bool waited_gate( demos::gate_kind_t kind ) noexcept;
	// a gate's volume: its map box when the map's entity of that name is a
	// brush, else the ball of gate_reach around it.
	volume_t volume_of( const demos::gate_t& gate, const demos::map_io_t* io ) noexcept;
	// every entity of the map whose outputs lead to the gate, through any
	// inputs (a visited list, max_depth): a source ends its way back.
	std::vector< std::size_t > behind( const demos::map_io_t& io, const demos::gate_t& gate );
	// a button (by name or place) is one of a gate's sources (behind).
	bool leads_to( const demos::map_io_t& io, const std::vector< std::size_t >& sources, const char* name, const vector_t& position ) noexcept;
	// the first tick from from on (to before until, -1: no end) that a
	// track's hull meets the volume; -1 for none.
	template < typename moment_t >
	std::int32_t first_meet( const std::vector< moment_t >& moments, const volume_t& volume, std::int32_t from, std::int32_t until ) noexcept {
		for( const moment_t& moment : moments ) {
			if( until >= 0 && moment.m_tick >= until )
				break;
			if( moment.m_tick >= from && meets( volume, moment.m_position ) )
				return moment.m_tick;
		}
		return -1;
	}
	// the map's entity of a targetname (any case); null for none.
	const demos::map_io_entity_t* named( const demos::map_io_t& io, const char* name ) noexcept;
	// an output's target names the entity (a target may end in '*').
	bool targets( const std::string& target, const std::string& name ) noexcept;
	// a button change or outcome (its targetname and place) is the map's
	// button: by name, or by place for an unnamed one.
	bool same_button( const demos::map_io_entity_t& button, const char* name, const vector_t& position ) noexcept;
}
