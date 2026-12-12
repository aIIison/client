#pragma once

#include "boards/board_panel.h"
#include "cm_model.h"

#include <cstddef>
#include <cstdint>

// the board column of the run-finished panel (#1078): the chamber's Top
// places, and Around me with this run placed at its rank among its
// neighbours, as plain rows from the board panel the browser shows, and the
// PB history's sparkline. Portable and UI-free, so the tests check it;
// cm_finish_screen binds it. Built when the panel opens or the boards answer,
// never per frame.
namespace p2sr::cm {
	// one place of the finish board, as RML binds it.
	struct finish_board_row_t {
		std::int32_t  m_row;                                    // the panel's row, which Watch takes; -1 for this run
		char          m_rank[ 8 ];                              // "#12"; "—" for a run whose place isn't known
		char          m_name[ 2 * leaderboard::max_name + 4 ];  // "i spider", "a & b" for coop
		char          m_runners[ 2 ][ leaderboard::max_name ];  // coop: the players apart, each in their robot's colour
		std::uint64_t m_ids[ 2 ];                               // each runner's SteamID64; 0 when unknown
		char          m_avatars[ 2 ][ 48 ];                     // each runner's picture (ui_images source); empty until it loads
		char          m_time[ 16 ];
		bool          m_you;         // the player's own board run, or this run
		bool          m_run;         // this run, which is not on the board yet
		bool          m_gap_before;  // places are left out above this one
		bool          m_has_demo;
		bool          m_coop;
		bool          m_roles;                 // coop: the first runner is blue, the second orange
		bool          m_has_runner_demo[ 2 ];  // coop: each player's own
		std::int32_t  m_runner;                // the runner whose demo Watch plays
	};

	// one bar of the PB history's sparkline.
	struct finish_bar_t {
		std::int32_t m_height;  // percent of the sparkline's height
		bool         m_pb;      // the newest PB
		char         m_time[ 16 ];
	};

	inline constexpr std::size_t max_finish_board_rows{ boards::max_panel_rows + 1 };

	// the places Around me shows above and below this run.
	inline constexpr std::size_t finish_around_each{ 3 };

	// the first places of the board. returns the row count.
	std::size_t build_top_rows( const boards::board_panel_t& panel, finish_board_row_t* rows, std::size_t capacity ) noexcept;

	// this run among its neighbours on the panel's board: the places around
	// where its time ranks, and the run itself. replaces_own: the run is the
	// player's new board time, so their old place on the board gives way to
	// it; otherwise it only shows where its time would rank. rank is the
	// run's place, 0 when the panel's rows don't say (it falls between the
	// top and the player's old place, or past the last row shown). returns
	// the row count.
	std::size_t build_around_rows( const boards::board_panel_t& panel, std::int32_t ticks, bool replaces_own, finish_board_row_t* rows, std::size_t capacity, std::int32_t& rank ) noexcept;

	// the sparkline of a chamber's PB history (records newest first, as
	// merge_history gives them): one bar per PB, oldest first, as tall (in
	// percent of the sparkline) as its time against the others, with the time, the
	// newest one marked. returns the bar count.
	std::size_t build_pb_bars( const pb_record_t* records, std::size_t count, finish_bar_t* bars, std::size_t capacity ) noexcept;

	// the bars at most.
	inline constexpr std::size_t max_pb_bars{ 8 };
}
