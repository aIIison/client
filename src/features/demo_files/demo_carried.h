#pragma once

#include "demos/demo_values.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// what the player who recorded a coop demo carried (#914): each object they
// picked up, when they let go of it and where it went from the pickup until
// it came to rest, on the server's clock, from the entities in the demo's
// packets (demo_entities.h). docs/re/coop.md ("What a coop player carries,
// in its demo") has where each value comes from.
namespace p2sr::demos {
	// how far back before a pickup an object's flight is kept, in ticks, and
	// the longest gap between two packets that moved it for it to have kept
	// moving (a guest's packets come every 3 or 4 ticks).
	inline constexpr std::int32_t catch_window{ 90 };
	inline constexpr std::int32_t catch_gap{ 8 };

	struct carried_t {
		std::int32_t m_entity;       // its index (edict) in the run's game
		char         m_class[ 64 ];  // its server class: CPropWeightedCube
		std::int32_t m_picked;       // the server's tick of the first packet it is held in
		std::int32_t m_held;         // and of the last one
		std::int32_t m_dropped;      // of the first it isn't held in; -1 when held to the end
		std::int32_t m_rest;         // of its path's end: at rest, taken by the other player or the demo's end
		// the server's tick of the last packet that moved it before the
		// pickup; -1 when none did. an object still moving on the world's
		// clock until then (a dropper's cube falling) isn't where the run
		// took it when the partner's clock runs ahead (#1026).
		std::int32_t m_moved;
		// where it was in each packet that moved it, from the pickup to the
		// end, as moments on the server's clock (m_tick): position and
		// angles; the rest is zero.
		std::vector< demo_moment_t > m_path;
		// caught in flight: where it was in each packet that moved it in the
		// catch_window ticks before the pickup, while it kept moving up to it
		// (a ball flung across the room on the world's clock, Bridge
		// Testing's at 1724, #1026). empty for one at rest.
		std::vector< demo_moment_t > m_coming{ };
		// its m_iName; empty when it has none (#1032).
		char m_name[ 64 ]{ };
		// m_path is a guess, not the demo's (recorded_partner::guess_held_path).
		bool m_guessed{ };
	};

	// what the other player picked up, as the recording player's demo saw it
	// (#965): the object, its server class and name (m_iName; empty when it
	// has none), and the server's tick of the first packet it is held in and of
	// the first it isn't; -1 when it never let go.
	struct taken_t {
		std::int32_t m_entity;
		char         m_class[ 64 ];
		char         m_name[ 64 ];
		std::int32_t m_tick;
		std::int32_t m_dropped;
	};

	// what a demo's packets show of the cubes and balls players can carry: one that
	// moved, one a player has in hand from then on, one let go, and one that is gone.
	enum class object_event_t : std::uint8_t {
		moved,
		held,
		dropped,
		gone,
	};
	struct object_place_t {
		std::int32_t   m_entity;
		object_event_t m_event;
		demo_moment_t  m_place;  // the server's tick, and where one that moved is
	};

	// a dropped object is followed this long at most.
	inline constexpr std::int32_t longest_settle{ 600 };

	// the recording player's carried objects, in pickup order; empty for a
	// single-player demo or one whose entities can't be read. with others,
	// what the other player picked up too, in order, and with objects, where
	// every cube and ball went, by tick. false when the demo isn't a coop one that
	// could be read to its end.
	bool read_carried( const std::uint8_t* bytes, std::size_t size, std::vector< carried_t >& carried, std::vector< taken_t >* others = nullptr,
	                   std::vector< object_place_t >* objects = nullptr );
}
