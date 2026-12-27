#pragma once

#include "demo_files/demo_robot_track.h"
#include "demo_files/map_io.h"
#include "game_state.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// the ground a run's robots used, for a partner that walks back to its run (docs/recorded_partner.md, "On foot").
// build_ways finds it once, on the loader thread; way_search.h looks for a way over it in our game.
namespace p2sr::recorded_partner {
	struct replay_demo_t;

	// one place is kept for each cell this wide, in units.
	inline constexpr float way_cell{ 32.0f };

	// a robot in the air this near over the floor it left or came to has ground under it too: runners hop most of the
	// time.
	inline constexpr float hop_most{ 64.0f };

	// a way goes over pieces from one place to another, this long and this far up or down at most: the game's step.
	inline constexpr float piece_most{ 64.0f };
	inline constexpr float piece_rise{ 18.0f };

	// how far the floor under a hop may be from where the run says it is.
	inline constexpr float floor_error{ 32.0f };

	// more places than this are left out.
	inline constexpr std::size_t most_places{ 8192 };

	// a place a robot of the run had.
	struct way_place_t {
		vector_t     m_at;     // its feet, over the floor in a hop
		float        m_floor;  // the floor's height there, as the run says
		std::int32_t m_tick;   // the run's tick the runner was there first; -1 where the partner was too
	};

	// a box of the map no way goes through: a fizzler, on or off, or a faith plate.
	struct way_box_t {
		vector_t m_mins;
		vector_t m_maxs;
	};

	struct way_ground_t {
		std::vector< way_place_t > m_places;
		std::vector< way_box_t >   m_boxes;
		std::size_t                m_pairs{ };  // of places near enough for a piece, each way
	};

	// the demo's m_ways, from its moments and what build_body found, the runner's track (null: none) and the map's
	// entities (null: none). allocates: the loader thread's.
	void build_ways( replay_demo_t& demo, const demos::robot_track_t* partner, const demos::robot_track_t* runner,
	                 const demos::map_io_t* io );

	// a piece may lead from a place on the ground to another, as far as the run says.
	bool in_reach( const vector_t& from, const way_place_t& to ) noexcept;

	// how much memory it takes, in bytes.
	std::size_t bytes_of( const way_ground_t& ground ) noexcept;
}
