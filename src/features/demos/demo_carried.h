#pragma once

#include "demo_values.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// what the player who recorded a coop demo carried (#913): each object they
// picked up, when they let go of it and where it went from the pickup until
// it came to rest, on the server's clock, from the entities in the demo's
// packets (demo_entities.h). docs/re/coop.md ("What a coop player carries,
// in its demo") has where each value comes from.
namespace p2sr::demos {
	struct carried_t {
		std::int32_t m_entity;       // its index (edict) in the run's game
		char         m_class[ 64 ];  // its server class: CPropWeightedCube
		std::int32_t m_picked;       // the server's tick of the first packet it is held in
		std::int32_t m_held;         // and of the last one
		std::int32_t m_dropped;      // of the first it isn't held in; -1 when held to the end
		std::int32_t m_rest;         // of its path's end: at rest, taken by the other player or the demo's end
		// where it was in each packet that moved it, from the pickup to the
		// end, as moments on the server's clock (m_tick): position and
		// angles; the rest is zero.
		std::vector< demo_moment_t > m_path;
	};

	// a networked entity handle's index and the handle of none (11 index
	// bits and 10 serial bits).
	inline constexpr std::uint32_t handle_index_mask{ 0x7ff };
	inline constexpr std::uint32_t no_handle{ 0x1fffff };
	// cell coordinates count from the world's corner, this far from its middle.
	inline constexpr float cell_origin{ 16384.0f };
	// a dropped object is followed this long at most.
	inline constexpr std::int32_t longest_settle{ 600 };

	// where a cell-coded origin is in the world: cell times the cell's
	// width (2 to the cell bits) from the world's corner, plus the offset in
	// it.
	float cell_coordinate( std::int64_t cell, std::int64_t cell_bits, float offset ) noexcept;

	// the recording player's carried objects, in pickup order; empty for a
	// single-player demo or one whose entities can't be read. false when the
	// demo isn't a coop one that could be read to its end.
	bool read_carried( const std::uint8_t* bytes, std::size_t size, std::vector< carried_t >& carried );
}
