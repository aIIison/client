#pragma once

#include "bridge/bridge_logic.h"
#include "demo_files/demo_carried.h"
#include "demo_files/demo_entities.h"
#include "demo_files/demo_lasers.h"
#include "demo_files/map_io.h"
#include "demos/demo_values.h"
#include "run_path.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// the objects a run's player held, caught and let go of (cubes, balls, turrets): held_from and drops_from
// take them from what its demo carried, match_entity finds ours for each.
namespace p2sr::recorded_partner {
	// one of our cubes and balls, as it is seen from tick to tick (falls.cpp).
	struct seen_object_t {
		std::int32_t m_index;
		vector_t     m_position;  // a tick ago
		vector_t     m_rest;      // and where it has been since this server tick
		std::int32_t m_since;
		std::int32_t m_left{ -1 };  // the server tick it left the place it lay at
		bool         m_touched{ };  // a player had it since it lay still
	};

	struct replay_demo_t;

	// -- ours of the run's object --

	// how far our object may be from the run's to be taken for it, in units:
	// a hold in our game ends some way from the run's.
	inline constexpr float match_reach{ 96.0f };

	// how far our object in the run's own index may be: a dropper's cube comes some ticks later in our game
	// than in the run, still falling when the run took it (Buttons' 225 units above).
	inline constexpr float own_reach{ 512.0f };

	// the edicts looked through for it.
	inline constexpr std::int32_t max_entity_index{ sdk::MAX_EDICTS };

	// one of our server's entities by index; false for none.
	using entity_fn_t = bool ( * )( void* context, std::int32_t index, server_entity_t& entity );

	// a class a player can pick up: cubes, physics props, turrets and balls.
	bool carriable( const char* class_name ) noexcept;

	// our entity for the run's object at a tick where the run had it at position; -1 for none.
	// the one in the run's own index when it can be carried and is within reach or own_reach, else the
	// nearest such within reach.
	std::int32_t match_entity( std::int32_t recorded, const vector_t& position, entity_fn_t entity, void* context,
	                           float reach = match_reach );

	// -- what it let go of --

	// how long after its rest a dropped object's place is compared with the run's, and how long at least
	// before the run's player picks it up again (ours may press a few ticks sooner).
	inline constexpr std::int32_t rest_check_ticks{ 60 };
	inline constexpr std::int32_t pickup_margin{ 8 };

	// an object the run's player let go of: the run's ticks it is put on its recorded path, from the first
	// after the last packet that had it in hand to where it came to rest.
	struct partner_drop_t {
		std::int32_t                        m_entity;  // the run's index
		std::int32_t                        m_from;
		std::int32_t                        m_to;
		std::int32_t                        m_check;       // when its rest is compared with the run's
		std::vector< demos::demo_moment_t > m_path;        // from the last packet in hand on
		std::int32_t                        m_ours{ -2 };  // our index; -1 none, -2 not looked for yet
		bool                                m_checked{ };  // its rest compared with the run's
		bool                                m_left{ };     // it isn't moved: its carry is done, or it fell before the partner went back
	};

	// the drops of what the demo's player carried, in drop order: one held to
	// the end, or without a place after its last packet in hand, has none.
	void drops_from( const std::vector< demos::carried_t >& carried, std::vector< partner_drop_t >& drops );

	// the first drop whose rest isn't checked by a tick; drops in order.
	std::size_t first_drop( const std::vector< partner_drop_t >& drops, std::int32_t tick ) noexcept;

	// -- what fell --

	// an object of the run that fell with nobody's hand in it (falls.h), from the
	// tick it left its place or was made until it lay still.
	struct partner_fall_t {
		std::int32_t                        m_entity;  // the run's index
		std::vector< demos::demo_moment_t > m_path;
		bool                                m_lay{ };      // it lay before, not made in the air
		std::int32_t                        m_ours{ -1 };  // our index while it is on the way
		std::int32_t                        m_at{ };       // the tick of the way it is at
		vector_t                            m_off{ };      // and how far from it, easing away
		std::int32_t                        m_easing{ };
	};

	// -- what it held --

	// an object the run held is put back in the player's hands once ours has been this far from there, in
	// units, for held_grace ticks in a row: the run's packets are 3 or 4 ticks apart, and a portal moves the
	// player and what it holds at once.
	inline constexpr float        held_reach{ 128.0f };
	inline constexpr std::int32_t held_grace{ 4 };

	// how far in front of the eye an object without places in the demo is taken to be held.
	inline constexpr float held_distance{ 64.0f };

	// a laser's beam end this near what the run held is on it:
	// a reflection cube's middle is 27 units from where a beam meets it.
	inline constexpr float laser_reach{ 48.0f };

	// an object the run's player held. while the run holds it, ours is kept in front of the player.
	// through a portal of its own that didn't land in our game the player is moved past the wall, and what
	// it holds would stay behind it (Bridge Testing's ball, which opens the first door).
	struct partner_held_t {
		std::int32_t                        m_entity;      // the run's index
		std::int32_t                        m_from;        // the first packet it is held in
		std::int32_t                        m_to;          // the first it isn't; the demo's end when held to it
		std::vector< demos::demo_moment_t > m_path;        // where it was in each packet in hand
		std::int32_t                        m_ours{ -2 };  // our index; -1 none, -2 not looked for yet
		std::int32_t                        m_off{ };      // ticks in a row ours was away from the player's hands

		// from the demo (carried_t): the run's last tick it moved before the pickup, its places before a
		// catch in flight, its m_iName, and whether its path is a guess.
		std::int32_t                        m_moved{ -1 };
		std::vector< demos::demo_moment_t > m_coming{ };
		char                                m_name[ 64 ]{ };
		bool                                m_guessed{ };

		bool m_flown{ };  // ours was put on its flight this level (Replay::fly)
		bool m_done{ };   // the run's whole carry is so in our game already: it isn't carried again (Replay::finish_carry)
		bool m_only{ };   // the map has just this one, and makes no other when it is gone (find_only_ones)

		// the last tick on a floor before it takes it: where the partner waits for it (find_waits); -1 none.
		std::int32_t m_wait_at{ -1 };

		// our index before it was last looked for anew (Replay::remember_objects), or as its flight began; -1 none.
		std::int32_t m_had{ -1 };
	};

	// the partner holds the object on this tick of its run, picked up before it.
	bool carries( const partner_held_t& held, std::int32_t tick ) noexcept;

	// the run's last fall of what a carry took, with no other carry of the partner's in between; null for none.
	const partner_fall_t* fall_before( const replay_demo_t& demo, const partner_held_t& held ) noexcept;

	// the drop that ends a carry; null for none.
	const partner_drop_t* drop_of( const replay_demo_t& demo, const partner_held_t& held ) noexcept;

	// from the carry of a number back to the first of those that brought its object there: the next one begins where that
	// did. not past a tick, nor one the runner made.
	std::int32_t first_carry( const replay_demo_t& demo, std::int32_t index, std::int32_t from ) noexcept;

	// the run's object was taken again after a carry, by either player, up to a tick.
	bool taken_since( const replay_demo_t& demo, const partner_held_t& held, std::int32_t tick ) noexcept;

	// where it waits for the object of each carry (lost_object.cpp).
	void find_waits( replay_demo_t& demo ) noexcept;

	// which carries took what the map has only one of: a dropper makes its cubes from a template.
	void find_only_ones( const demos::map_io_t& io, std::vector< partner_held_t >& held ) noexcept;

	// ours is looked for anew, and flies again.
	void look_anew( partner_held_t& held ) noexcept;

	// the partner had an object since a tick, before it picks it up again.
	bool had_since( const replay_demo_t& demo, const partner_held_t& held, std::int32_t tick ) noexcept;

	// the tick the runner took what the partner picks up from them, or after them; -1 when they didn't have it last.
	std::int32_t brought_by_runner( const replay_demo_t& demo, const partner_held_t& held ) noexcept;

	// the spans the demo's player held something, in pickup order.
	void held_from( const std::vector< demos::carried_t >& carried, std::vector< partner_held_t >& held );

	// the same as what the other player's demo has of it: when it was picked up, and let go of.
	void taken_from( const std::vector< demos::carried_t >& carried, std::vector< demos::taken_t >& taken );

	// an object made during the run (a dropper's cube) has no places in the demo: its class's baseline comes in a
	// string table update, which the demo reader doesn't read. while held, it is taken to be held_distance in front of
	// the player's eye, one place for each of the player's moments in hand.
	void guess_held_path( const std::vector< demos::demo_moment_t >& moments, demos::carried_t& carried );

	// where the game holds an object for a player: along their view, as far from the eye as the run held it up to a tick.
	vector_t held_in_front( const replay_demo_t& demo, const partner_held_t& held, std::int32_t tick,
	                        const path_t& player ) noexcept;

	// leaves the strikes, by tick, whose beam end was on what the run held then: what that object turned on
	// happened on its laser's thinks.
	// (Turret Ninja's reflection cube, whose beam burns turret_1 on one think and turret_2 on the next.)
	void strikes_on_held( std::vector< demos::laser_strike_t >& strikes, const std::vector< partner_held_t >& held );

	// -- what it caught in flight --

	// an object the run caught in flight comes on the world's clock (Bridge Testing's ball_fake, flung every 300
	// ticks), so ours is put on the run's flight and never waited for. a catch moved catch_travel units or more in its
	// flight, and was catch_apart from the player when they last stood, at least catch_lead ticks before.
	inline constexpr std::int32_t catch_lead{ 30 };
	inline constexpr float        catch_travel{ 256.0f };
	inline constexpr float        catch_apart{ 128.0f };

	// ours this near the run's flight is left alone: a dropper's cube that falls in step.
	inline constexpr float catch_reach{ 48.0f };

	// the run's tick of that moment before the catch of held, and where its
	// object was then; false when held isn't a catch.
	bool catch_hold( const replay_demo_t& demo, const partner_held_t& held, std::int32_t& tick,
	                 vector_t& place ) noexcept;

	// where the run's object was at the start of its kept flight, and its speed there: ours of the same name is put
	// there and flies on as the run's did (the map's own cycle started at its load, so it can't be lined up). false
	// when held isn't a catch, has no name, or its flight is one place.
	bool flight_start( const replay_demo_t& demo, const partner_held_t& held, demos::demo_moment_t& start,
	                   vector_t& velocity ) noexcept;
}
