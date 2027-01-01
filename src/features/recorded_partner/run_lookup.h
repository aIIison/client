#pragma once

#include "demo_files/demo_gates.h"
#include "demo_files/demo_robot_track.h"
#include "demo_files/demo_runner.h"
#include "demo_files/map_io.h"
#include "demos/demo_values.h"
#include "player_size.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// looking things up in a run's recording and in its map: which gate was open at a
// tick, where a robot was, what a button leads to. nothing here changes them.
namespace p2sr::recorded_partner {
	struct partner_outcome_t;
	struct replay_demo_t;

	// no tick, entity, press or link: what a lookup by number answers when there is none.
	inline constexpr std::int32_t none{ -1 };

	// -- a robot's way --

	// the robot's moment at or before tick, null before the first or in a gap
	// of the track (max_moment_gap).
	const demos::track_moment_t* moment_at( const std::vector< demos::track_moment_t >& moments,
	                                        std::int32_t                                tick ) noexcept;

	// a step from one place at a tick to another at a later tick faster
	// than fastest_player: a portal trip.
	bool trip( std::int32_t from_tick, const vector_t& from, std::int32_t to_tick, const vector_t& to ) noexcept;
	// a robot's step from one moment into the next one: that, or marked as one (mark_trips).
	bool tripped( const demos::track_moment_t& from, const demos::track_moment_t& to ) noexcept;

	// a crouch of ours within this many ticks of one of the run's player is taken for the same one.
	inline constexpr std::int32_t crouch_ticks{ 3 };
	// the run's player was crouched within crouch_ticks of a tick.
	bool crouched_near( const std::vector< demos::runner_state_t >& runner, std::int32_t tick ) noexcept;

	// -- the gates --

	inline bool open_at( const demos::gate_t& gate, std::int32_t tick ) noexcept {
		return gate.m_open <= tick && ( gate.m_close < 0 || gate.m_close > tick );
	}

	// the targetname of the entity whose change opened a gate. a door's own is that of all its parts, up to their last '-'.
	const char* opener_name( const replay_demo_t& demo, const demos::gate_t& gate ) noexcept;
	// owner's portal up at tick nearest to at, within gate_reach; null for none.
	const demos::gate_t* portal_near( const std::vector< demos::gate_t >& gates, std::int32_t owner, std::int32_t tick,
	                                  const vector_t& at ) noexcept;
	// an entity's gate of a kind, open at a tick; null for none.
	const demos::gate_t* gate_of( const std::vector< demos::gate_t >& gates, demos::gate_kind_t kind,
	                              std::int32_t entity, std::int32_t tick ) noexcept;
	// the other portal of a portal's owner, open at a tick; null for none.
	const demos::gate_t* paired( const std::vector< demos::gate_t >& gates, const demos::gate_t& one,
	                             std::int32_t tick ) noexcept;
	// the earlier close at or after a tick of a pair, the gate that closes then; null for none.
	const demos::gate_t* closing( const demos::gate_t* entry, const demos::gate_t* exit, std::int32_t tick ) noexcept;
	// a gate a robot can wait at: a door, fizzler, mover or projector.
	bool waited_gate( demos::gate_kind_t kind ) noexcept;

	// -- the place a gate is met in --

	// its map box (m_box, m_mins and m_maxs in the world) when the map's entity of
	// that name is a brush, else the ball of gate_reach around m_center.
	struct volume_t {
		bool     m_box;
		vector_t m_mins;
		vector_t m_maxs;
		vector_t m_center;
	};

	volume_t volume_of( const demos::gate_t& gate, const demos::map_io_t* io ) noexcept;
	// the one of a box alone.
	volume_t volume_of_box( const vector_t& mins, const vector_t& maxs ) noexcept;

	// a standing hull at feet meets the volume.
	bool meets( const volume_t& volume, const vector_t& feet ) noexcept;

	// the first tick from from on (to before until, -1: no end) that a
	// track's hull meets the volume; -1 for none.
	template < typename moment_t >
	std::int32_t first_meet( const std::vector< moment_t >& moments, const volume_t& volume, std::int32_t from,
	                         std::int32_t until ) noexcept {
		for( const moment_t& moment : moments ) {
			if( until >= 0 && moment.m_tick >= until )
				break;

			if( moment.m_tick >= from && meets( volume, moment.m_position ) )
				return moment.m_tick;
		}

		return -1;
	}

	// -- the partner's presses and shots --

	// the button that shoots a portal of the pair, 1 or 2.
	std::uint32_t shot_button( std::int32_t portal ) noexcept;

	// the partner's press of a button that did what the demo has at tick: the
	// command of the last one in [tick - outcome_early - shot_span, tick];
	// tick - outcome_early without one.
	std::int32_t press_act( const replay_demo_t& demo, std::uint32_t button, std::int32_t tick ) noexcept;
	// its shot that placed or ended a portal at tick: a hold's limit is the act
	// that ends what it holds, not the demo's tick a packet later.
	std::int32_t shot_act( const replay_demo_t& demo, const demos::gate_t& portal, std::int32_t tick ) noexcept;

	// the first tick after one that a button of the run came up; -1 when it never did.
	std::int32_t came_up( const std::vector< demos::press_change_t >& presses, std::int32_t button,
	                      std::int32_t after ) noexcept;
	// the tick the partner let go of a floor button it pressed; -1 when it
	// never did, or the button came up some other way.
	std::int32_t held_until( const replay_demo_t& demo, const partner_outcome_t& press ) noexcept;

	// -- the map's entities --

	// how far an input is followed back to its buttons and triggers.
	inline constexpr int max_depth{ 8 };
	// an unnamed button of the map is a press or an outcome this near.
	inline constexpr float button_reach{ 32.0f };

	// the map's entity of a targetname (any case); null for none.
	const demos::map_io_entity_t* named( const demos::map_io_t& io, const char* name ) noexcept;
	// an output's target names the entity (a target may end in '*').
	bool targets( const std::string& target, const std::string& name ) noexcept;

	// the entities of the map that are the gate: its name, and a door's
	// parts (named gate-...).
	bool part_of_gate( const demos::gate_t& gate, const demos::map_io_entity_t& entity ) noexcept;
	// a source of a gate: a button, or a trigger with a box.
	bool gate_source( const demos::map_io_entity_t& entity ) noexcept;
	// every entity of the map whose outputs lead to the gate, through any
	// inputs (a visited list, max_depth): a source ends its way back.
	std::vector< std::size_t > behind( const demos::map_io_t& io, const demos::gate_t& gate );

	// a button (by name or place) is one of a gate's sources (behind).
	bool leads_to( const demos::map_io_t& io, const std::vector< std::size_t >& sources, const char* name,
	               const vector_t& position ) noexcept;
	// for how many ticks one of them opens the gate: a timed button that closes it itself as it comes up again.
	// -1 when it doesn't.
	std::int32_t opens_for( const demos::map_io_t& io, const std::vector< std::size_t >& sources,
	                        const demos::gate_t& gate, const char* name, const vector_t& position );
	// a button change or outcome (its targetname and place) is the map's
	// button: by name, or by place for an unnamed one.
	bool same_button( const demos::map_io_entity_t& button, const char* name, const vector_t& position ) noexcept;
}
