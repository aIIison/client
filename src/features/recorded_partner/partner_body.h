#pragma once

#include "bridge/bridge_logic.h"
#include "demo_files/demo_carriers.h"
#include "demo_files/demo_gates.h"
#include "demo_files/demo_robot_track.h"
#include "demos/demo_values.h"
#include "game_state.h"
#include "runner_way.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// the partner's body (docs/recorded_partner.md, "The partner's body"): it takes the next step of its recording
// only if our game's world lets a body take it. build_body finds once what each step and jump needs (the loader
// thread); next_step then asks our game every server tick, and allocates, locks and formats nothing.
namespace p2sr::recorded_partner {
	struct replay_demo_t;

	// -- its size --

	// the swept body's half width: the player's 16, less 3 for the error of a
	// guest's filled in path. the runner is pushed off the rest (beside,
	// run_path.h).
	inline constexpr float body_half{ 13.0f };
	// its lowest point over the feet: one over the game's step height, so a
	// stair or a floor is never in the way.
	inline constexpr float body_lift{ 19.0f };
	// and to ask whether its feet are in the world: the track's error, as a packet has it.
	inline constexpr float feet_lift{ 2.0f };
	// a door of ours that opened this much later than the run's is no more in its way: a packet's tick, and the press that
	// began it in our game, are off by a tick or two.
	inline constexpr std::int32_t door_late{ 2 };
	// its highest, standing and crouched: one under the player's.
	inline constexpr float body_top{ 71.0f };
	inline constexpr float body_top_ducked{ 35.0f };

	// a floor is looked for from the game's step height over the feet to as far
	// under them: a hop that lands between two packets has none on the floor
	// (Team Retrieval's 926 is 9 over it).
	inline constexpr float floor_over{ 18.0f };
	// a bridge only this far under, as another may lie 14 under a missing one (Wall Block).
	inline constexpr float floor_under{ 8.0f };
	// a body this near a linked portal's middle may be partly in it, where a
	// sweep means nothing: half a portal's height, the hull's half width, and 2.
	inline constexpr float portal_zone{ 72.0f };
	// the run's robots touched where their boxes were this near.
	inline constexpr float robots_touch{ 8.0f };

	// -- why it stands --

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
		object,   // what its run picks up next isn't there (lost_object.cpp)
		aside,    // it walks beside its path, to where the runner's portal is (partner_aside.h)
		back,     // it fell, and gets back to its run (way_back.h)
	};

	const char* body_reason_name( body_reason_t reason ) noexcept;

	// -- what the recording needed --

	enum class body_item_kind_t : std::uint8_t {
		trip,    // through a pair of portals
		funnel,  // in a funnel
		floor,   // on something that isn't the world
		gate,    // past the middle of a door or moving part
	};

	// what the partner does about a flight's need that our game hasn't at the takeoff. required: the run's partner saw
	// it before it jumped, so it stands. trusted: the runner made it only after that, so it stands until the runner is
	// in place. ignored: it jumps.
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

		// in m_gates: a trip's entry and exit, or the pair a floor is seen through, or the first of a door's name; -1
		// not known.
		std::int32_t m_gates[ 2 ]{ -1, -1 };
		// in m_carriers: a funnel's, or a floor's bridge; -1 not known, or no bridge.
		std::int32_t m_carrier{ -1 };

		// in m_gate_changes: the one that left the door as it went past it, or that set the moving part of a floor
		// going.
		std::int32_t m_state{ -1 };
		// how long it had been so on its flight's first step; 0 or under: it came then or later.
		std::int32_t m_state_age{ };
		// the tick of the door's next other state; -1 none.
		std::int32_t m_state_end{ -1 };

		bool         m_on_runner{ };         // a floor: the runner
		bool         m_landing{ };           // a moving part's: the flight lands on it
		bool         m_dropped{ };           // a moving part's: it opened under it
		std::int32_t m_trusted_until{ -1 };  // a trusted one: the tick the runner had made it

		// a trip's; -1 not known.
		std::int32_t m_clear{ -1 };        // the last tick before it with the body clear of the entry's plane
		std::int32_t m_clear_after{ -1 };  // the first from it on with the body clear of the exit's
		std::int32_t m_stand{ -1 };        // the last it can stand on up to m_clear, clear of the trips before it too
	};

	// a stretch off the ground, a funnel ride in it.
	struct flight_t {
		std::int32_t m_takeoff;     // the on-ground tick before it
		std::int32_t m_landing;     // the on-ground tick after it; -1 when the track ends in it
		std::size_t  m_first_item;  // its needs, in the demo's m_items
		std::size_t  m_item_count;
	};

	// fills the demo's m_on_ground, m_rests, m_flights, m_acts and m_items (by m_tick)
	// and its portals' m_needed from what the demo holds and both robots' tracks (no
	// runner's: nothing is trusted). allocates: the loader thread's.
	void build_body( replay_demo_t& demo, const demos::robot_track_t& partner, const demos::robot_track_t* runner );

	// whether a robot is on the ground on each tick from 0 to its last moment (its moments on the run's clock, portal
	// trips marked, and its robot track): it stood on something, as the packet of the tick after says (one shows what
	// ran up to the tick before it).
	void on_ground_ticks( const std::vector< demos::demo_moment_t >& moments, const demos::robot_track_t& track,
	                      std::vector< bool >& out );

	// the flights in them, by tick, without their items. one with no ground
	// before it (the track starts in the air) isn't one: nothing took off.
	void flights_from( const std::vector< bool >& on_ground, std::vector< flight_t >& out );

	// an entity of this name is the door or moving part, or a part of the door
	// (gates_from: a part's name up to its last '-').
	bool names_part( const demos::gate_t& gate, const char* name ) noexcept;

	// -- asking the demo --

	// on the ground at a tick, in a list as on_ground_ticks fills it, or in the demo's;
	// false outside it.
	bool on_ground_at( const std::vector< bool >& on_ground, std::int32_t tick ) noexcept;
	bool on_ground_at( const replay_demo_t& demo, std::int32_t tick ) noexcept;
	// at rest in a funnel or a portal's hole at a tick: not on a floor.
	bool rests_at( const replay_demo_t& demo, std::int32_t tick ) noexcept;

	// it stands on a floor, not at rest off it.
	inline bool on_floor( const replay_demo_t& demo, std::int32_t tick ) noexcept {
		return on_ground_at( demo, tick ) && !rests_at( demo, tick );
	}
	// its path goes through a portal on the step to a tick.
	bool trips_on( const replay_demo_t& demo, std::int32_t tick ) noexcept;
	// the last tick of its track.
	std::int32_t last_tick( const replay_demo_t& demo ) noexcept;

	// what an item that has them points at: the portals of its pair, the change
	// that left its door as it was.
	const demos::gate_t&        entry_of( const replay_demo_t& demo, const body_item_t& item ) noexcept;
	const demos::gate_t&        exit_of( const replay_demo_t& demo, const body_item_t& item ) noexcept;
	const demos::gate_change_t& state_of( const replay_demo_t& demo, const body_item_t& item ) noexcept;
	// the door or moving part it goes past or stands on, the first of its name in m_gates; -1 for none.
	std::int32_t part_of( const replay_demo_t& demo, const body_item_t& item ) noexcept;

	// -- our game, as the rules read it --

	// entities of our game, by index.
	struct body_entities_t {
		const std::int32_t* m_indices;
		std::size_t         m_count;
	};

	// one function for each live read, all with m_context, and what is known already.
	struct body_world_t {
		void* m_context;

		// a box moved from one place to another, as EngineBridge::sweep. what
		// it can't be asked (false) counts as free.
		// only null and a count of 1: every entity, not the world.
		bool ( *m_sweep )( void* context, const vector_t& from, const vector_t& to, const vector_t& mins,
		                   const vector_t& maxs, const std::int32_t* only, std::size_t count, std::int32_t skip,
		                   sweep_t& out );
		// some robot's two live portals do the recorded pair's job.
		bool ( *m_pair_serves )( void* context, const demos::gate_t& entry, const demos::gate_t& exit );
		// the portals the recorded stretch came out of at a tick of the track are served, its projector is on.
		bool ( *m_carrier_serves )( void* context, const demos::carrier_use_t& use, std::int32_t tick );
		// our door or moving part is as the recorded change left it, as the
		// run's partner went past it, and has been for at least age ticks.
		bool ( *m_gate_open )( void* context, const demos::gate_change_t& state, std::int32_t age );
		// a linked portal's middle is within reach of place.
		bool ( *m_portal_near )( void* context, const vector_t& place, float reach );
		// how far some robot's two live portals stand beside the recorded pair, each on
		// its surface: 0 for a pair that serves, else of the nearest. false for none.
		bool ( *m_pair_shift )( void* context, const demos::gate_t& entry, const demos::gate_t& exit, vector_t& in,
		                        vector_t& out );

		// the runner.
		player_state_t m_runner;
		std::int32_t   m_runner_entity;
		bool           m_players_collide;
		// for what they are only about to make: not for getting back on its track.
		bool m_trusts{ true };
		// it plays this part a second time: the runner may be past what they made for it by now.
		bool m_again{ };
		// how many ticks of the track's the newest command its player ran is behind.
		std::int32_t m_behind{ };

		// what may be in the way: the light bridges, and one list for each of the demo's m_gates.
		body_entities_t        m_bridges;
		const body_entities_t* m_gate_entities;

		// how far beside its path the partner is at a tick of its track and at the next
		// (partner_aside.h), whether its way through a moved pair is free, and
		// what it holds (-1: nothing), which is in nobody's way.
		std::int32_t m_aside_tick{ -1 };
		vector_t     m_aside[ 2 ]{ };
		bool         m_way_free{ };
		std::int32_t m_held_entity{ -1 };
		// an entity dissolves: what is left of it is in nobody's way either. null: nothing does.
		bool ( *m_dissolves )( void* context, std::int32_t entity ){ };

		// for its way on foot (way_search.h): a box moved past the count entities listed, and what the runner holds, which
		// makes way as they do (-1: nothing).
		bool ( *m_sweep_past )( void* context, const vector_t& from, const vector_t& to, const vector_t& mins,
		                        const vector_t& maxs, const std::int32_t* past, std::size_t count, sweep_t& out ){ };
		std::int32_t m_runner_held{ -1 };
	};

	// -- its next step --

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

	// Rule 1: why the partner's body can't move from its place at tick - 1 to
	// its place at tick now.
	body_reason_t step_blocked( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept;

	// Rule 3: why the partner, at the flight's takeoff, doesn't jump now: a
	// need of the flight, or the runner standing still in its way.
	body_reason_t flight_blocked( const replay_demo_t& demo, const flight_t& flight,
	                              const body_world_t& world ) noexcept;

	// what the partner stands on at a tick of its track is there, or the funnel it rests in, unless its way on is
	// free: the world always is. up to its takeoff, which step_blocked doesn't ask for (the recorded floor is late
	// there): only of one that stands.
	bool floor_there( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept;

	// one off its track, as the game moves it.
	struct loose_body_t {
		vector_t m_at{ };
		bool     m_grounded{ };
		bool     m_lay{ };   // on the ground a tick ago too
		float    m_rise{ };  // how far what it lies on took it up since
	};

	// it a tick later.
	loose_body_t moved_on( const loose_body_t& before, const player_state_t& player ) noexcept;

	// what rises or sinks less than this in a tick is at rest.
	inline constexpr float lies_rise{ 0.1f };

	// where one released at a tick goes on with its run: the tick of its jump, up to last, nearest to where it is now. on
	// the ground only the jump's landing, or the ride there on a moving part once ours is as high and goes the same way.
	// -1 while that is farther than jump_reach, something is in the way, or the step after it isn't free.
	std::int32_t takes_up( const replay_demo_t& demo, std::int32_t tick, std::int32_t last, const loose_body_t& body,
	                       const body_world_t& world ) noexcept;

	// -- the parts of it that a way beside its path asks too --

	// the recorded place at a tick, and where the partner is then: beside it by the world's m_aside.
	vector_t place_at( const replay_demo_t& demo, std::int32_t tick ) noexcept;
	vector_t place_beside( const replay_demo_t& demo, std::int32_t tick, const body_world_t& world ) noexcept;

	// something is under the partner at a tick, down to depth under its feet or, if
	// the step there takes it up, under the place it leaves. with_world: a floor of
	// the world's counts too. met: the entity that is there, optional.
	bool floor_below( const replay_demo_t& demo, std::int32_t tick, float depth, bool with_world,
	                  const body_world_t& world, std::int32_t* met = nullptr ) noexcept;
	// what an item needs isn't there; a floor, on the step to a tick.
	body_reason_t missing( const replay_demo_t& demo, const body_item_t& item, std::int32_t tick,
	                       const body_world_t& world ) noexcept;
	// nothing at all, the world too, is in the body's way from one place to another on
	// the step to a tick. the runner isn't asked about (step_blocked does), and near a
	// portal nothing can be. met is the entity in it, 0 the world.
	bool step_free( const replay_demo_t& demo, std::int32_t tick, const vector_t& from, const vector_t& to,
	                const body_world_t& world, std::int32_t* met = nullptr ) noexcept;
	// crouched at a place in the air, where its run stood at a tick, it has room to stand as well.
	bool stands_up( const replay_demo_t& demo, std::int32_t at, const vector_t& place,
	                const body_world_t& world ) noexcept;

	// -- beside its path (partner_aside.h) --

	// why a way beside the path isn't free (way_free).
	struct way_stop_t {
		std::int32_t m_tick{ -1 };
		const char*  m_why{ "" };
		vector_t     m_at{ };         // the body's place there
		std::int32_t m_entity{ -1 };  // what blocks it, 0 the world
	};

	// where the partner is beside its path.
	struct aside_state_t {
		vector_t m_off{ };   // at the track's tick
		vector_t m_next{ };  // at the next, or after a walking step

		const body_item_t* m_item{ };  // the moved trip the answer is for; null: none
		vector_t           m_in{ };    // that trip's shifts
		vector_t           m_out{ };
		bool               m_free{ };         // its whole way is free
		bool               m_through{ };      // it took a moved trip and isn't clear of its exit yet
		std::int32_t       m_asked{ -1 };     // the server tick its way was asked for
		std::int32_t       m_asked_at{ -1 };  // and the track's
		way_stop_t         m_stop{ };         // what was wrong, when it isn't free
	};
}
