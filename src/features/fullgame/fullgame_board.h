#pragma once

#include "fullgame/fullgame.h"
#include "fullgame/run_demos.h"
#include "fullgame/speedrun_board.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// the Full game screen's Board tab (docs/recorded-partner-plan.md,
// FB4): a speedrun.com fullgame board as plain rows the screen binds, in the
// challenge mode board's look. Portable and UI-free, so the tests check it
// with the recorded answers.
namespace p2sr::fullgame {
	// the rows bound at once: the list's row window (ui/elements/row_window.h), the
	// rows in view and spare rows on both sides.
	inline constexpr std::size_t board_window_rows{ 24 };

	// the board's pages: the list loads the next one as its window
	// comes within this many rows of the end.
	inline constexpr std::int32_t board_page_margin{ static_cast< std::int32_t >( board_window_rows ) };

	// where the board's pages are. speedrun.com's leaderboard answer has no
	// offset: a page is the board asked again board_top places deeper, and
	// its runs past the last place held are appended, so the rows held keep
	// their places.
	struct board_pages_t {
		std::int32_t m_top;     // the places held: the last page answered's top
		bool         m_asking;  // a page is out
		bool         m_failed;  // the last page couldn't load; retry_page asks it again
		bool         m_ended;   // the board has no more runs
	};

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

	// the rows of a window of capacity runs from first on, each in its
	// row_window_slot. a slot that holds its run already isn't formatted
	// again; a new board starts with every slot's m_run at -1. returns the
	// rows bound.
	std::size_t fill_board_window( const std::vector< speedrun::run_t >& runs, std::int32_t first, board_row_t* rows,
	                               std::size_t capacity );

	// the top to ask the next page for, now that the list's window ends at
	// window_end (one past its last row) of held rows; 0 for none: a page
	// is out, the last one failed, the board ended or the window is far
	// from the end. the caller asks it and sets m_asking.
	std::int32_t next_page( const board_pages_t& pages, std::size_t held, std::int32_t window_end ) noexcept;

	// a page's answer: runs is the board to the page's top, or null when it
	// couldn't load. appends the runs past held's last place and returns how
	// many; the board ends with a page shorter than its top or one that adds
	// nothing.
	std::size_t take_page( board_pages_t& pages, std::vector< speedrun::run_t >* runs,
	                       std::vector< speedrun::run_t >& held );

	// Retry: the failed page's top, to ask again; 0 when none failed.
	std::int32_t retry_page( board_pages_t& pages ) noexcept;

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
	watch_bounds_t watch_bounds( const category_t& category, const std::vector< std::string >& paths,
	                             const std::string& game_root, std::int32_t board_ticks = no_time );

	// the line above the rows: "100 runs from speedrun.com", "No runs on
	// this board yet".
	void format_board_head( std::size_t count, char* buffer, std::size_t size ) noexcept;
}
