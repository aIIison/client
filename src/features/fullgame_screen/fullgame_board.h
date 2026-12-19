#pragma once

#include "fullgame/fullgame.h"
#include "run_demos/run_demos.h"
#include "speedrun/speedrun_board.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the Full game screen's Board tab (#1426, docs/recorded-partner-plan.md,
// FB4): a speedrun.com fullgame board as plain rows the screen binds, in the
// challenge mode board's look. Portable and UI-free, so the tests check it
// with the recorded answers.
namespace p2sr::fullgame {
	// the runs shown: the board's top, which is all the client asks for.
	inline constexpr std::size_t max_board_rows{ static_cast< std::size_t >( speedrun::board_top ) };

	// what a run's demos are to the client.
	enum class demo_links_t : std::int32_t {
		none,          // the run links no demos
		link_only,     // it links them where the client can't download from
		downloadable,  // at least one link the client fetches (FB2)
	};

	// one run as the tab shows it.
	struct board_row_t {
		std::int32_t m_run;  // into the board's runs
		char         m_rank[ 8 ];
		char         m_name[ 100 ];         // "i spider", "a & b" for coop
		char         m_runners[ 2 ][ 48 ];  // coop: the two apart
		bool         m_coop;                // two runners
		char         m_time[ 24 ];          // the shared format: "1:02:03.45"
		char         m_date[ 16 ];          // "2024-05-01"; empty without one
		std::int32_t m_demos;               // demo_links_t
		char         m_demos_note[ 96 ];    // why Watch is off; empty when downloadable
		bool         m_has_video;
	};

	// what the run's comment links, and why it can't be watched when it
	// can't, in the player's words.
	demo_links_t demo_links( const speedrun::run_t& run, char* note, std::size_t size );

	// one run as a row; index is its place in the board's runs.
	board_row_t board_row( const speedrun::run_t& run, std::int32_t index );

	// the board's rows, as many as capacity holds. returns the row count.
	std::size_t build_board_rows( const std::vector< speedrun::run_t >& runs, board_row_t* rows, std::size_t capacity );

	// what Watch plays of a run's sorted demos (run_demos::sort_demos): one
	// robot's view through the run. a coop run often links both runners'
	// demos, so each level would play twice; it keeps the first demo's
	// robot, and the other robot's demo only for a level the first has
	// none of. demos with no robot known are all kept.
	std::vector< std::string > watch_paths( const std::vector< run_demos::demo_t >& demos );

	// a watched run's time through its demos (paths, in the run's order;
	// #1478). a run whose last demo has its speedrun timer's count (SAR's,
	// demos::stamp::run_segments) gets each demo's time from it, as the
	// board times the run, and ends on board_ticks (the board's time;
	// no_time: the count's). without one, each demo counts its length as
	// the playback plays it (demos::playback_ticks); the start: a new game's, or the
	// category's fixed one (Long Fall), on the first demo's tick 0; the end:
	// as the live timer's end rules fire, judged from the demos as the
	// boards judge a chamber's rules (boards/demo_rules.h) with the maps'
	// files under game_root: an entity rule's first firing in a demo of its
	// map, a map end rule at its map's last demo's end; the last of them for
	// a category that needs every one, else the first. reads whole demos and
	// maps: on the download's thread.
	watch_bounds_t watch_bounds( const category_t& category, const std::vector< std::string >& paths, const std::string& game_root, std::int32_t board_ticks = no_time );

	// the line above the rows: "100 runs from speedrun.com", "No runs on
	// this board yet".
	void format_board_head( std::size_t count, char* buffer, std::size_t size ) noexcept;
}
