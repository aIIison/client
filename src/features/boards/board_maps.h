#pragma once

#include <cstddef>
#include <cstdint>

// the boards name a chamber by its Steam map id ("47458" is Portal Gun);
// the client by its map file. this is the official chambers' table, taken
// from the boards' /maps answer (tests/fixtures/leaderboard/maps.json,
// matched by name and chapter), so a board loads without asking for the
// catalogue first.
namespace p2sr::boards {
	struct board_map_t {
		const char* m_file;      // map file name, as cm_maps has it
		const char* m_steam_id;  // the id every board endpoint takes
	};

	// every chamber of cm_maps, in its order.
	extern const board_map_t board_maps[];
	extern const std::size_t board_map_count;

	// the chamber's Steam map id; null for a map without a board.
	const char* board_map_id( const char* map ) noexcept;

	// the chamber (into cm_maps) a Steam map id names; -1 for none.
	std::int32_t board_map_index( const char* steam_id ) noexcept;
}
