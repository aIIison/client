#pragma once

#include "store.h"
#include "workshop/map_names.h"

#include <cstddef>
#include <cstdint>

// the Demos screen's rows: the demo index in words, filtered (build_rows) and sorted (sort_rows), and the names a
// demo's file may get.
namespace p2sr::demos {
	// -- a demo in words --

	// the size of a demo's file that is missing.
	inline constexpr std::int64_t missing_file{ -1 };

	// the map's name for people ("Portal Carousel"), else its file's, without the folders of a workshop map's name.
	const char* map_display_name( const char* map ) noexcept;

	// what a demo is: "Full game" for one of a fullgame or chapter run's, "Challenge mode" or "Coop" for a chamber's,
	// "Workshop" for a workshop map's, else "Other". the index keeps no category, so it comes from the file and the map.
	const char* demo_category( const demo_t& demo ) noexcept;

	// true when it has a time but shows only the attempt's last part (last_part_name).
	bool shows_last_part( const demo_t& demo ) noexcept;

	// its time as every list shows it, or "Reset".
	void format_demo_time( const demo_t& demo, char* buffer, std::size_t size ) noexcept;

	// where a map sits in the game's play order; unknown maps go last.
	std::size_t game_order( const char* map ) noexcept;

	// -- rows --

	// one demo row, as RML binds it.
	struct demo_row_t {
		std::int32_t  m_index;  // into the screen's index, which pick( ) takes
		char          m_map[ workshop::max_shown_name ];
		char          m_category[ 24 ];
		char          m_time[ 24 ];  // "1:35.13", or "Reset"
		char          m_date[ 24 ];  // "2026-11-29 14:03", UTC like the file names
		char          m_size[ 16 ];  // "2.4 MB", or "Missing"
		bool          m_pb;
		bool          m_last_part;
		bool          m_missing;
		std::uint32_t m_map_order;  // not shown: the map's place in the game, for sorting
	};

	// what the rows are cut down to.
	struct row_filter_t {
		const char* m_map;  // null or empty: every map
		bool        m_pbs_only;

		// matches the map's name, its file name with a workshop map's number, the category or the demo's file name, ignoring case; null or empty:
		// everything.
		const char* m_search;

		workshop::map_names_t m_names{ };
	};

	// the rows of index (newest first) that pass the filter, in the index's order. sizes holds each entry's file
	// size, missing_file when it isn't there. returns the row count.
	std::size_t build_rows( const demo_t* index, const std::int64_t* sizes, std::size_t count,
	                        const row_filter_t& filter, demo_row_t* rows, std::size_t capacity );

	// the column the rows are sorted by, in the order of the table's heads.
	enum class sort_t : std::int32_t {
		map,       // game order
		category,  // challenge mode, coop, full game, other, workshop
		time,      // resets last either way
		date,
		size,  // a missing file counts as the smallest
		count,
	};

	// the order a column sorts in when it is picked: newest and largest first, the rest from the top.
	bool sorts_descending( sort_t sort ) noexcept;

	// sorts built rows by a column; rows that tie keep the index's order.
	void sort_rows( demo_row_t* rows, std::size_t count, const demo_t* index, const std::int64_t* sizes, sort_t sort,
	                bool descending ) noexcept;

	// -- file names --

	// the longest name the card's field takes, without its ".dem".
	inline constexpr std::size_t max_demo_name{ 99 };

	// may a demo's name have it? on Windows the game reads a name in the system's code page: only in ASCII it is the
	// same file as ours. a playdemo line holds no quote or semicolon.
	bool playable_character( char character ) noexcept;
	bool playable_name( const char* name ) noexcept;

	// the name the card's field shows for a file: its own name without the folder and ".dem".
	void demo_name( const char* file, char* buffer, std::size_t size ) noexcept;

	// the file a rename makes: name (spaces around it and a ".dem" it ends with dropped) in the folder file is in, with
	// ".dem". false for a name a file can't have: empty, with a dot at either end, longer than max_demo_name, with one
	// of /\:*?<>|, or one the game can't play a demo by. an attempt's last part keeps saying so.
	bool rename_target( const char* file, const char* name, char* target, std::size_t size ) noexcept;
}
