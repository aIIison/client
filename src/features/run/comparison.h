#pragma once

#include "config.h"
#include "game_state.h"
#include "run/splits.h"

#include <cstddef>
#include <cstdint>

// what an attempt is measured against: the PB, the best segments, or a run from the boards. free functions
// that never allocate; Timer hands them what it knows.
namespace p2sr::timer {
	// ---- what the splits compare against ------------------------------------

	// the setting that picks it (Settings, Timer; the CM browser's panel;
	// p2sr_compare). its choices are comparison_choices( ), stored by id.
	inline constexpr const char* compare_setting = "timer_compare";

	enum class comparison_t : std::uint8_t {
		// the PB run's splits and final time ("pb", the default): the faster of the local PB and the player's board run
		personal_best,
		best_segments,  // the golds added up split by split; the final is the sum of best ("best")
		world_record,   // the WR on the chamber's board: its time, and its splits from the boards or its demo ("wr")
		board_run,      // a run chosen on the chamber's Board tab, the same way ("run")
		count
	};

	inline constexpr std::size_t comparison_count{ static_cast< std::size_t >( comparison_t::count ) };

	// the setting's entries, in comparison_t order.
	const setting_choice_t* comparison_choices( ) noexcept;

	// "pb", "best", "wr", "run"; null for a bad value.
	const char* comparison_id( comparison_t comparison ) noexcept;

	// what the HUD's splits panel calls it: "PB", "Best segments", "WR",
	// "Board run".
	const char* comparison_short_label( comparison_t comparison ) noexcept;

	// the comparison with this id; false for anything else.
	bool comparison_named( const char* id, comparison_t& comparison ) noexcept;

	// what a comparison is built from: the PB's splits and time, the golds
	// (best segments in route order), and the board run compared against
	// (the WR or a chosen run): its time and its splits, from the boards or
	// worked out from its demo, when known.
	struct comparison_source_t {
		const split_t* m_pb_splits;
		std::size_t    m_pb_split_count;
		std::int32_t   m_pb_ticks;
		const split_t* m_golds;
		std::size_t    m_gold_count;
		std::int32_t   m_board_run_ticks;
		const split_t* m_board_run_splits;
		std::size_t    m_board_run_split_count;
		const split_t* m_route{ };  // the route's checkpoints: the trigger set's with the PB's times, else the PB's
		std::size_t    m_route_count{ };
		std::int32_t   m_finish_gold{ };  // the best segment from the last split to the finish; no_time when unknown

		// the runs' own splits, one per player at a coop checkpoint:
		// the ones above are checkpoints.
		const split_t* m_pb_hits{ };
		std::size_t    m_pb_hit_count{ };
		const split_t* m_board_run_hits{ };
		std::size_t    m_board_run_hit_count{ };
	};

	// ---- pace against a compared run's path -----------------------------------

	// where a compared run's player was, m_ticks into the run: from its
	// demo, for a run whose splits can't be had.
	struct path_point_t {
		std::int32_t m_ticks;
		vector_t     m_position;  // feet, as player_state_t::m_position
	};

	// the most points a path keeps: a demo holds one every second tick, so
	// this is over four minutes; a longer run keeps every few.
	inline constexpr std::size_t max_path_points{ 8192 };

	// how near (in units) a point of the path must be to count as where the
	// player is on it.
	inline constexpr float path_match_distance{ 160.0f };

	// the point of a path the player is at: the nearest one within path_match_distance, or count when none
	// is. it looks around the last match (hint) first, so a place the route passes twice keeps the pass
	// the player is on, then on the whole path. hint == count means no match yet.
	std::size_t match_path( const path_point_t* path, std::size_t count, const vector_t& position,
	                        std::size_t hint ) noexcept;

	// ---- what the splits compare against, built --------------------------------

	// the splits (cumulative, route order) and final time an attempt is measured against (comparison_t).
	// a board run whose splits aren't known names the route's splits (the golds' while no route is known)
	// without times, so they show "-". returns the split count; final_ticks is no_time when unknown.
	std::size_t build_comparison( comparison_t comparison, const comparison_source_t& source, split_t* splits,
	                              std::size_t capacity, std::int32_t& final_ticks ) noexcept;

	// ---- each coop player against the same player in the comparison ----------

	// the comparison's split of each player at a coop checkpoint, under the player's own split name
	// ("Ground Blue"): the PB's or the board run's own, and for best_segments the checkpoint before it
	// plus the player's gold (player_segment_start). compare is build_comparison's result. a player the
	// run has no split of gets none. returns the split count.
	std::size_t build_player_comparison( comparison_t comparison, const comparison_source_t& source,
	                                     const split_t* compare, std::size_t compare_count, split_t* splits,
	                                     std::size_t capacity ) noexcept;

	// one player at a split row: their own split, when they reached it and
	// what they are measured against.
	struct player_pill_t {
		// the player's own split ("Ground Orange"); "" when the row has none of theirs
		char         m_split[ max_store_split_name ];
		std::int32_t m_ticks;    // when they reached it; no_time before
		std::int32_t m_compare;  // the same player's split in the comparison; no_time without one
		bool         m_gold;     // their segment to it beat their gold
	};

	// a row's players: Blue (Atlas) first, then Orange (P-body). a row of
	// no player's has neither.
	struct row_players_t {
		// the row as it reads: "Button" for one player's "Button Orange", whose pill names the player
		char          m_name[ max_store_split_name ];
		player_pill_t m_players[ 2 ];
	};

	// the players of a split row: a checkpoint ("Ground"), or a split only one player has ("Button Orange").
	// a player is there when the trigger set (rules), the attempt's splits (hits) or the comparison's
	// player splits (compare) name their split. only a chamber where those name a pair has players, so a
	// solo chamber's "Blue Gel" stays a split of its own.
	void row_players( const char* row, const char* const* rules, std::size_t rule_count, const live_split_t* hits,
	                  std::size_t hit_count, const split_t* compare, std::size_t compare_count,
	                  row_players_t& players ) noexcept;
}
