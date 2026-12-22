#pragma once

#include "bridge_logic.h"
#include "demos/demo_carriers.h"
#include "demos/demo_gates.h"
#include "demos/demo_robot_track.h"
#include "demos/demo_values.h"
#include "game_state.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// the partner's body (#1550, docs/recorded_partner.md, "The partner's body"): the
// partner takes the next step of its recording only if our game's world lets
// a body take it, and leaves the ground only when the whole jump can be made.
// what a step or a flight needs is found once in the recording (build_body,
// on the loader thread); step_blocked and flight_blocked then ask our game,
// through body_world_t, whether it is there. nothing in them allocates, locks
// or makes a string: they run every server tick.
namespace p2sr::recorded_partner {
	struct replay_demo_t;

	// the swept body's half width: the player's 16, less 3 for the error of a
	// guest's filled in path. the runner is pushed off the rest (beside,
	// replay.h).
	inline constexpr float body_half{ 13.0f };
	// its lowest point over the feet: one over the game's step height, so a
	// stair or a floor is never in the way.
	inline constexpr float body_lift{ 19.0f };
	// its highest, standing and crouched: one under the player's.
	inline constexpr float body_top{ 71.0f };
	inline constexpr float body_top_ducked{ 35.0f };
	// a floor is looked for from the game's step height over the feet to as far
	// under them: a hop that lands between two packets has none on the floor
	// (Team Retrieval's 926 is 9 over it). a bridge only this far under, as
	// another may lie 14 under a missing one (Wall Block).
	inline constexpr float floor_over{ 18.0f };
	inline constexpr float floor_under{ 8.0f };
	// a body this near a linked portal's middle may be partly in it, where a
	// sweep means nothing: half a portal's height, the hull's half width, and 2.
	inline constexpr float portal_zone{ 72.0f };
	// the runner is in place this near a place of the run's runner.
	inline constexpr float ready_reach{ 128.0f };
	// the run's robots touched where their boxes were this near.
	inline constexpr float robots_touch{ 8.0f };

	// why the partner can't take a step or a jump; none when it can.
	enum class body_reason_t : std::uint8_t {
		none,
		portals,  // the pair it went through isn't there
		runner,   // the runner is in the way
		door,     // a door or moving part is
		bridge,   // a light bridge is
		floor,    // nothing to stand on
		funnel,   // the funnel it rode isn't there
		ready,    // the runner isn't in place for what the jump trusts them for, or a tie's act (Rule 5)
		keep,     // Rule 5: the runner hasn't used what its next act ends
		sync,     // Rule 5: the runner isn't as far on their flight
	};

	const char* body_reason_name( body_reason_t reason ) noexcept;

	// entities of our game, by index.
	struct body_entities_t {
		const std::int32_t* m_indices;
		std::size_t         m_count;
	};

	// our game as the rules read it: one function for each live read, all with
	// m_context, and what is known already.
	struct body_world_t {
		void* m_context;
		// a box moved from one place to another, as EngineBridge::sweep. what
		// it can't be asked (false) counts as free.
		// only null and a count of 1: every entity, not the world.
		bool ( *m_sweep )( void* context, const vector_t& from, const vector_t& to, const vector_t& mins, const vector_t& maxs, const std::int32_t* only,
		                   std::size_t count, std::int32_t skip, sweep_t& out );
		// some robot's two live portals do the recorded pair's job.
		bool ( *m_pair_serves )( void* context, const demos::gate_t& entry, const demos::gate_t& exit );
		// the portals the recorded stretch came out of are served, its projector is on.
		bool ( *m_carrier_serves )( void* context, const demos::carrier_use_t& use );
		// our door or moving part is as the recorded change left it, as the
		// run's partner went past it, and has been for age ticks.
		bool ( *m_gate_open )( void* context, const demos::gate_change_t& state, std::int32_t age );
		// a linked portal's middle is within reach of place.
		bool ( *m_portal_near )( void* context, const vector_t& place, float reach );

		player_state_t         m_runner;
		std::int32_t           m_runner_entity;
		bool                   m_players_collide;
		bool                   m_trusts{ true };  // the runner for what they are only about to make: not for getting back on its track
		std::int32_t           m_behind{ };       // how many ticks of the track's the newest command its player ran is behind
		body_entities_t        m_bridges;
		const body_entities_t* m_gate_entities;  // one for each of the demo's m_gates
	};

	// a stretch off the ground, a funnel ride in it.
	struct flight_t {
		std::int32_t m_takeoff;     // the on-ground tick before it
		std::int32_t m_landing;     // the on-ground tick after it; -1 when the track ends in it
		std::size_t  m_first_item;  // its needs, in the demo's m_items
		std::size_t  m_item_count;
	};

	enum class body_item_kind_t : std::uint8_t {
		trip,    // through a pair of portals
		funnel,  // in a funnel
		floor,   // on something that isn't the world
		gate,    // past the middle of a door or moving part
	};

	// what the partner does about a flight's need that our game hasn't at the
	// takeoff. required: the run's partner saw it before it jumped, so it
	// stands. trusted: the runner made it only after that, so it stands until
	// the runner is in place. ignored: it jumps.
	enum class body_verdict_t : std::uint8_t {
		required,
		trusted,
		ignored,
	};

	// one thing the partner's path needs of the world, on the track's ticks.
	struct body_item_t {
		body_item_kind_t m_kind;
		body_verdict_t   m_verdict{ body_verdict_t::ignored };  // of its flight, or of the step to it outside one
		std::int32_t     m_tick;                                // the first step that needs it
		std::int32_t     m_until;                               // the last
		std::int32_t     m_gates[ 2 ]{ -1, -1 };                // in m_gates: a trip's entry and exit, or the pair a floor is seen through, or the first of a door's name; -1 not known
		std::int32_t     m_carrier{ -1 };                       // in m_carriers: a funnel's, or a floor's bridge; -1 not known, or no bridge
		std::int32_t     m_state{ -1 };                         // in m_gate_changes: the one that left the door as it went past it, or that set the moving part of a floor going
		std::int32_t     m_state_age{ };                        // how long it had been so on its flight's first step; 0 or under: it came then or later
		std::int32_t     m_state_end{ -1 };                     // the tick of the door's next other state; -1 none
		bool             m_on_runner{ };                        // a floor: the runner
		bool             m_landing{ };                          // a moving part's: the flight lands on it
		std::int32_t     m_trusted_until{ -1 };                 // a trusted one: the tick the runner had made it
	};

	// an entity of this name is the door or moving part, or a part of the door
	// (gates_from: a part's name up to its last '-').
	bool names_part( const demos::gate_t& gate, const char* name ) noexcept;

	// the place is within reach of one a robot had from one tick to another
	// (its moments): a person waits where the run's robot went, not where it
	// was as the wait began.
	bool was_near( const std::vector< demos::track_moment_t >& moments, std::int32_t from, std::int32_t to, const vector_t& place, float reach ) noexcept;

	// where the run's runner (its moments) was with the partner on a tick of its
	// track, between their packets too: they are up to 11 ticks apart. on a trip
	// they are on the way into the one portal, then on from the other. false off
	// their track.
	bool runner_place( const std::vector< demos::track_moment_t >& moments, std::int32_t tick, vector_t& place ) noexcept;
	// the last tick up to one that a packet of theirs is of: how far along they
	// were is only known there. the tick itself off their track.
	std::int32_t known_at( const std::vector< demos::track_moment_t >& moments, std::int32_t tick ) noexcept;
	// and how far a place is from there; the largest float off their track.
	float away_at( const std::vector< demos::track_moment_t >& moments, std::int32_t tick, const vector_t& place ) noexcept;

	// the tick of the partner's track at which the run's runner (its moments) was
	// where ours is: the nearest place of the first stretch between two ticks that
	// is in ready_reach of them, the last of equal ones. -1 for none.
	std::int32_t along( const std::vector< demos::track_moment_t >& moments, std::int32_t first, std::int32_t last, const vector_t& place ) noexcept;

	// a place is on the run's runner's way (its moments) from one tick to another, and
	// not on their way there, where it may come by near it: up to a second before they
	// were nowhere nearer to it, by more than spare.
	bool got_to( const std::vector< demos::track_moment_t >& moments, std::int32_t from, std::int32_t last, const vector_t& place, float spare ) noexcept;

	// the runner got to where the run's was from a tick to a last one, or is less
	// than slack ticks behind it at the first, and then doesn't stand if the run's was
	// moving: what the partner does at that tick isn't that much too early for them.
	bool in_time( const std::vector< demos::track_moment_t >& moments, std::int32_t tick, std::int32_t last, std::int32_t slack, const player_state_t& runner ) noexcept;

	// whether a robot is on the ground on each tick from 0 to its last moment
	// (its moments on the run's clock, portal trips marked, and its robot
	// track): it stood on something, as the packet of the tick after says (one
	// shows what ran up to the tick before it).
	void on_ground_ticks( const std::vector< demos::demo_moment_t >& moments, const demos::robot_track_t& track, std::vector< bool >& out );

	// the flights in them, by tick, without their items. one with no ground
	// before it (the track starts in the air) isn't one: nothing took off.
	void flights_from( const std::vector< bool >& on_ground, std::vector< flight_t >& out );

	// at rest in a funnel at a tick: not on a floor.
	bool rests_at( const replay_demo_t& demo, std::int32_t tick ) noexcept;

	// fills the demo's m_on_ground, m_rests, m_flights and m_items (by m_tick)
	// and its portals' m_needed from its moments, commands, gates and their
	// changes and carriers, the partner's own robot track and the runner's (null: nothing is trusted). allocates: the loader thread's.
	void build_body( replay_demo_t& demo, const demos::robot_track_t& partner, const demos::robot_track_t* runner );

	// Rule 1: why the partner's body can't move from its place at tick - 1 to
	// its place at tick now.
	body_reason_t step_blocked( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept;

	// Rule 3: why the partner, at the flight's takeoff, doesn't jump now: a
	// need of the flight, or the runner standing still in its way.
	body_reason_t flight_blocked( const replay_demo_t& demo, const flight_t& flight, const body_world_t& world ) noexcept;

	enum class body_choice_t : std::uint8_t {
		go,
		stand,
		release,  // in the air, where it can't stand
	};
	struct body_step_t {
		body_choice_t m_choice;
		body_reason_t m_reason;
	};

	// what the partner on a tick of its track does about the next one.
	// a track that ends there goes on.
	body_step_t next_step( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept;

	// what the partner stands on at a tick of its track is there, or the funnel
	// it rests in, unless its way on is free: the world always is. up to its
	// takeoff, which step_blocked doesn't ask for (the recorded floor is late
	// there): only of one that stands.
	bool floor_there( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept;
	// where one released in the air at a tick takes its jump up again: of the
	// same flight, up to last, the tick whose place is the nearest to where it
	// is now. -1 while that is farther than jump_reach, something is in the way
	// to it, or the step after it isn't free. one that is on the ground again takes
	// it up at the flight's landing only, as high as that.
	std::int32_t takes_up( const replay_demo_t& demo, std::int32_t tick, std::int32_t last, const vector_t& at, bool grounded, const body_world_t& world ) noexcept;
}
