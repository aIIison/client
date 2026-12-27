#pragma once

#include "game_state.h"
#include "partner_aside.h"
#include "partner_body.h"
#include "way_ground.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// a way on foot over the ground a run used, looked for in our game as it is now (docs/recorded_partner.md, "On foot"):
// reserve_search once, begin_search, then search_on each server tick. no game in here, and nothing but reserve_search
// allocates.
namespace p2sr::recorded_partner {
	// -- its limits, in server ticks --

	// the pieces tried a tick, and for how long at most.
	inline constexpr std::int32_t pieces_a_tick{ 32 };
	inline constexpr std::int32_t search_most{ 60 };

	// the longest walk, and the longest way with all its waits. past that an honest fade is better.
	inline constexpr std::int32_t walk_most{ 300 };
	inline constexpr std::int32_t trip_most{ 600 };

	// -- one piece --

	// a floor is asked for this often along a piece, so a gap wider than the player never lies between two.
	inline constexpr float floor_every{ 16.0f };

	enum class piece_t : std::uint8_t {
		blocked,
		free,
		ducked,  // crouched only
	};

	// a piece whose floor is this near the straight line between its ends is walked as that line.
	inline constexpr float even_most{ 1.0f };

	// the world's floor under a player at a place, from piece_rise over it down to a depth; false for none, or one that
	// isn't the world's.
	bool world_floor( const body_world_t& world, const vector_t& at, float depth, float& height ) noexcept;

	// what a player of full size meets from one place on the ground to another, on the floor between them: the world or
	// anything in it but both robots and what they hold, no floor of the world's, one more than a step up or down, a
	// linked portal near, or a box of the map's.
	piece_t way_piece( const way_ground_t& ground, const body_world_t& world, const vector_t& from,
	                   const vector_t& to ) noexcept;

	// -- the search --

	// a corner of the way; ducked: crouched on the piece that comes to it.
	struct way_corner_t {
		vector_t m_at;
		bool     m_ducked;
	};

	// a place as this search found it.
	struct way_node_t {
		vector_t     m_at;      // on our game's floor
		float        m_walked;  // units from the start
		std::int32_t m_from;
		bool         m_looked;  // its floor was looked for
		bool         m_floor;   // and is there
		bool         m_reached;
		bool         m_ducked;
	};

	// a piece still to try, by how long the way over it is at least.
	struct way_try_t {
		float        m_length;
		std::int32_t m_from;
		std::int32_t m_to;
	};

	struct way_search_t {
		// one for each place, then the start and the goal; those to try, a heap; and the way found, from the start.
		std::vector< way_node_t >   m_nodes;
		std::vector< way_try_t >    m_tries;
		std::vector< way_corner_t > m_corners;

		std::int32_t m_until{ };   // the run's tick: ground the runner used only later is left out
		std::int32_t m_ticks{ };   // it took so far
		std::int32_t m_pieces{ };  // tried so far
		double       m_spent{ };   // milliseconds, for the log
		double       m_worst{ };   // the most in a tick
	};

	enum class search_t : std::uint8_t {
		looks,
		found,
		none,
	};

	// makes room for the ways over a ground; nothing when it has.
	void reserve_search( const way_ground_t& ground, way_search_t& search );

	// from a place to a place, over ground used by a tick of the run. false when there is no ground.
	bool begin_search( const way_ground_t& ground, const vector_t& from, const vector_t& to, std::int32_t until,
	                   way_search_t& search ) noexcept;

	// a tick of it.
	search_t search_on( const way_ground_t& ground, const body_world_t& world, way_search_t& search ) noexcept;

	// the server ticks the way found takes on foot, at most.
	std::int32_t walk_ticks( const way_search_t& search ) noexcept;
}
