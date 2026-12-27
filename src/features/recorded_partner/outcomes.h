#pragma once

#include "carried_objects.h"
#include "demo_files/demo_gates.h"
#include "demos/demo_values.h"
#include "run_path.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// what the run's player did to the world (docs/recorded_partner.md, "The run's outcomes"): outcomes_from
// reads it from the demo; the console lines say when the same happens in our game, and do it when it doesn't.
namespace p2sr::recorded_partner {
	struct replay_demo_t;

	// -- one outcome --

	// one thing the run's player did to the world.
	enum class outcome_kind_t : std::uint8_t {
		press,    // a floor button went down under it
		release,  // and came up again as it left
		use,      // a pedestal or wall button it used
		pickup,
		drop,
		portal,
	};

	// an outcome on the run's clock, with what it was done to, and what came
	// of it in our game since the level started.
	struct partner_outcome_t {
		std::int32_t   m_tick;  // the server tick of the run's first packet that has it
		outcome_kind_t m_kind;
		std::int32_t   m_entity;      // the run's index; -1 for a portal
		char           m_name[ 96 ];  // a button's targetname; a portal's gate name ("orange portal 1")
		vector_t       m_position;    // the button's, the object's or the portal's place in the run
		std::int32_t   m_portal;      // a portal's 1 or 2
		vector_t       m_angles;      // a portal's facing in the run

		// in our game.
		std::int32_t m_landed{ -1 };     // our server tick it happened on; -1 not yet
		std::int32_t m_delivered{ -1 };  // our server tick it was done for the player; -1 not
		bool         m_echoed{ };        // what was done was heard back (relay_heard)
		bool         m_missed{ };        // neither: it couldn't be done
		bool         m_so{ };            // it landed as it was so already, with no act of the player's (Replay::land_done)
		std::int32_t m_armed{ -1 };      // the run's tick its relay was last looked for

		// a portal's.
		bool         m_misplaced{ };  // our shot put it elsewhere in its turn
		std::int32_t m_needed{ -1 };  // the track tick of the first step that goes through it; -1 none (build_body)
		vector_t     m_beside{ };     // m_position is this far from the run's place, clear of one still needed
		std::int32_t m_shot{ -1 };    // the run's tick our shot of it was made on; -1 not yet
	};

	// what became of a play's outcomes: they happened in our game on their own, were done for the player, or couldn't be.
	struct outcome_counts_t {
		std::uint32_t m_landed{ };
		std::uint32_t m_delivered{ };
		std::uint32_t m_missed{ };
		bool          m_reported{ };  // said in the log
	};

	// the outcome's kind as a word: press, release, use, pickup, drop, portal.
	const char* outcome_kind_name( outcome_kind_t kind ) noexcept;

	// it is something going down (pressed, used, picked up), not coming up.
	bool outcome_down( outcome_kind_t kind ) noexcept;

	// it is about an object in the player's hands: a pickup or a drop.
	bool outcome_in_hand( outcome_kind_t kind ) noexcept;

	// nothing more is to come of it in our game: it happened, was done for the player or was missed.
	bool settled( const partner_outcome_t& outcome ) noexcept;

	// it is still to come in our game: nothing came of it yet.
	void still_to_come( partner_outcome_t& outcome ) noexcept;

	// a portal that was to land beside the run's place is to land there again.
	void to_run_place( partner_outcome_t& outcome ) noexcept;

	// -- what the demo shows (outcomes_load.cpp) --

	// a floor button went down under the run's player when the player's middle
	// or what it held was this near it, in units, and nearer than the other player.
	inline constexpr float touch_reach{ 96.0f };

	// a button went down from the run's player's use when its eye was this
	// near it, in units, within use_lead ticks after the use.
	inline constexpr float        use_reach{ 192.0f };
	inline constexpr std::int32_t use_lead{ 12 };

	// how far a use reaches from the eye to what it uses at a run tick: straight, or through a pair of
	// portals open then (Buttons' two lower race_buttons are used through the floor portals beside them).
	// entry and exit are set to the pair's two when through them is shorter.
	float use_distance( const std::vector< demos::gate_t >& gates, std::int32_t tick, const vector_t& eye,
	                    const vector_t& target, const demos::gate_t** entry = nullptr,
	                    const demos::gate_t** exit = nullptr ) noexcept;

	// what the run's player did to the world, by tick: the floor buttons it went onto and off (touch_reach),
	// the button nearest to each use (use_distance), the objects it picked up and dropped, and its portals.
	// other: the other player's moments, for who was nearer to a floor button; null: no check.
	void outcomes_from( const replay_demo_t& demo, const std::vector< demos::demo_moment_t >* other,
	                    std::vector< partner_outcome_t >& outcomes );

	// the other robot's demo of the same run tells which buttons it pressed itself: the outcomes are made
	// again with its positions. false, and the outcomes as they were, for a demo of another run.
	bool share_outcomes( const std::uint8_t* other, std::size_t size, replay_demo_t& demo );

	// -- when it is its turn in our game --

	// how far, in the run's ticks, an outcome in our game may come before the run's packet that has it, and
	// after it before it is done for the player.
	// the run's own moment lies up to a guest's packet step (3 or 4 ticks) before its packet.
	inline constexpr std::int32_t outcome_early{ 6 };
	inline constexpr std::int32_t outcome_late{ 6 };

	// the run's ticks before an outcome its entity is set up to say when it
	// happens in our game (Replay's relay).
	inline constexpr std::int32_t outcome_arm{ 30 };

	// a step is asked for a tick before it, and ahead of that tick's outcomes:
	// what it needs of them is done this many ticks before it.
	inline constexpr std::int32_t step_lead{ 2 };

	// the track tick an outcome that didn't happen by itself is done on: outcome_late after the run's, but
	// sooner for some, as due_tick's steps say.
	std::int32_t due_tick( const partner_outcome_t& outcome ) noexcept;

	// -- the relay: our game says when an outcome's entity does it --

	// the relay entity's name; the console line makes it if it isn't there.
	inline constexpr const char* outcome_relay{ "p2sr_outcome" };

	// the console line that has our entity (the button named as in the run nearest its place, or the object or unnamed
	// button of class nearest at) tell the relay. false for a portal, which our game says itself. its OnPressed and
	// OnUnPressed, or OnPhysGunPickup and OnPhysGunDrop, send the relay "p2sr <slot> <the run's index> <1 or 0>".
	bool relay_command( const partner_outcome_t& outcome, std::int32_t slot, const char* class_name, const vector_t& at,
	                    std::string& command );

	// an input heard in our game that is the relay's: the slot, the run's
	// entity and whether it went down (pressed, picked up) or up.
	bool relay_heard( const char* target, const char* input, const char* parameter, std::int32_t& slot,
	                  std::int32_t& entity, bool& down ) noexcept;

	// -- done for the player --

	// the VScript expression for the split-screen player slot's (0, 1) entity.
	const char* player_script( std::int32_t slot ) noexcept;

	// the console line that does an outcome for the player slot, with the player as the activator: false for a portal.
	// PressIn or PressOut on a floor button, Use on a button or on the object (of class, at at) to pick it up, the
	// player's ForceDropPhysObjects to drop what it holds.
	bool deliver_command( const partner_outcome_t& outcome, std::int32_t slot, const char* class_name,
	                      const vector_t& at, std::string& command );

	// the run's runner still held an object as the partner picked it up at a tick: it took it out of their hands.
	bool handed_over( const replay_demo_t& demo, std::int32_t entity, std::int32_t tick ) noexcept;

	// -- the run's portals --

	// a portal the player placed in our game (0 the pair's first, 1 its second) on the run's tick is the run's
	// portal outcome: the same one of the pair, within portal_reach of the run's place, in its turn
	// (outcome_early before the run's tick to outcome_late after it).
	bool portal_lands( const partner_outcome_t& outcome, std::int32_t portal, const vector_t& position,
	                   std::int32_t tick ) noexcept;

	// the same, but our shot put it further from the run's place. it is placed for the player on the run's tick then,
	// not outcome_late after it. (Doors' orange portal 1 at 545 landed 687 units off; placed 8 ticks late, blue came
	// out of it after orange's next shot had moved the pair.)
	bool misplaced( const partner_outcome_t& outcome, std::int32_t portal, const vector_t& position,
	                std::int32_t tick ) noexcept;

	// our shot's portal at position covers a place where the runner's stood beside it in the run, and none of the live ones
	// is there: a late runner's would take ours down as it comes. so ours is moved to the run's place, as a misplaced one,
	// unless a live one is in the way there: no surface is checked for that move, and nothing pushes it clear.
	bool takes_room( const std::vector< demos::gate_t >& gates, std::int32_t runner, const partner_outcome_t& outcome,
	                 const vector_t& position, const std::vector< vector_t >& live ) noexcept;

	// where our game last placed one of the player's own portals since the
	// level started; not known before its first placement there.
	struct own_portal_t {
		vector_t m_position;
		bool     m_known;
	};

	// how near where our game last placed it, in units, the player's own
	// portal is looked for.
	inline constexpr float portal_find_reach{ 8.0f };

	// the prop_portal of the player slot's (0, 1) own pair, 1 or 2: the first whose linkage group is the player's
	// portal gun's, with that number (docs/re/portal_placement.md). -1 for none, or when the game doesn't say. a pair's
	// portals exist from the level's start, at the world's origin until first placed.
	std::int32_t linked_portal( entity_fn_t entity, void* context, std::int32_t slot, std::int32_t portal );

	// what becomes of a portal of the run's once its turn is past.
	enum class portal_fallback_t : std::uint8_t {
		landed,     // its own shot landed it
		linked,     // the player's own of that pair, by its linkage group, is moved to the run's place
		place,      // or the one where our game last placed it
		no_portal,  // neither is there: it is missed
	};
	portal_fallback_t portal_fallback( const partner_outcome_t& outcome, const own_portal_t& ours,
	                                   std::int32_t linked ) noexcept;

	// the console line that moves the player's own portal (the prop_portal of index linked, or the one at ours) to the
	// run's place and facing. false for any other outcome or fallback. its NewLocation input is the step that ends a
	// placement by a shot, without the shot (docs/re/portal_placement.md).
	bool place_portal_command( const partner_outcome_t& outcome, portal_fallback_t fallback, const own_portal_t& ours,
	                           std::int32_t linked, std::string& command );

	// the console line that takes the prop_portal of that index down.
	std::string close_portal_command( std::int32_t index );
}
