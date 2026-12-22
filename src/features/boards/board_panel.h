#pragma once

#include "board.h"
#include "leaderboard.h"
#include "robot.h"

#include <array>
#include <cstddef>
#include <cstdint>

// the board panel of the challenge mode browser: a window of a chamber's
// whole board, which the panel's row window (ui/elements/row_window.h) scrolls
// through (#1097), the player's place and their rank, as plain rows the
// browser binds. Portable and UI-free, so the tests check it with the
// recorded boards; boards.h feeds it from the leaderboard.
namespace p2sr::boards {
	// the places bound at once: the row window's capacity, the rows in view
	// and spare rows on both sides.
	inline constexpr std::size_t max_window_rows{ 24 };

	// one place on the panel, as RML binds it.
	struct board_row_t {
		std::int32_t  m_entry;                                  // into the board's entries, which watch takes
		char          m_rank[ 8 ];                              // "#12"
		char          m_name[ 2 * leaderboard::max_name + 4 ];  // "i spider", "a & b" for coop
		char          m_runners[ 2 ][ leaderboard::max_name ];  // coop: the same names apart, which take their robot's colour
		std::uint64_t m_ids[ 2 ];                               // each runner's SteamID64; 0 when unknown
		char          m_avatars[ 2 ][ 48 ];                     // each runner's picture (ui_images source); empty until it loads
		char          m_time[ 16 ];
		std::int32_t  m_ticks;  // the time, in ticks
		std::int32_t  m_place;  // the board place, from 1
		bool          m_you;    // the player's own place
		bool          m_coop;
		bool          m_roles;           // coop: the first runner is blue, the second orange
		std::int64_t  m_demos[ 2 ];      // each runner's demo id; 0 for none
		bool          m_has_demo[ 2 ];   // each runner's own
		bool          m_friends[ 2 ];    // each runner is a Steam friend (the panel fills it; the board doesn't know)
		bool          m_has_video[ 2 ];  // each runner's own YouTube or autorender video (#1100)
		bool          m_compared;        // the timer's splits compare against this run (#304)
	};

	// what the panel shows for one chamber.
	struct board_panel_t {
		std::array< board_row_t, max_window_rows > m_rows;        // the board's places from m_first on
		std::size_t                                m_count;       // of m_rows
		std::int32_t                               m_first;       // the caller asks for a window from here; kept, clamped to the board
		std::int32_t                               m_total;       // the places on the board
		std::int32_t                               m_own;         // the player's place (into the entries); -1 for none
		char                                       m_rank[ 48 ];  // "2311 runs on the board", "2311 runs, none of them yours"
		char                                       m_note[ 96 ];  // a quiet line: "Loading the board", "Offline · last loaded 3 h ago"; empty when fresh
		bool                                       m_loading;     // nothing to show yet
		bool                                       m_downloading;
		std::int32_t                               m_download_percent;  // 0 to 100; 0 while the size is unknown
		char                                       m_download[ 96 ];    // "Downloading the demo · 45%", or why the last download failed

		// the board run the timer compares against (#304), while it compares
		// against the WR or a chosen run: who it is, and how far its splits
		// got (format_run_status).
		bool m_comparing;
		char m_compare[ 192 ];      // "Your splits compare against i spider · 22.43 (#1)"; "Pick a run to race its splits."
		char m_compare_note[ 96 ];  // "3 splits from the run's demo", "Final time only: ..."; empty when not comparing
	};

	// the entry holding profile (a SteamID64 as text) as a runner; -1 for
	// none or an empty profile.
	std::int32_t find_entry( const leaderboard::board_entry_t* entries, std::size_t count, const char* profile ) noexcept;

	// who a coop run's first or second runner was; none where the board doesn't
	// say who hosted.
	robot_t runner_robot( const leaderboard::board_entry_t& entry, std::size_t runner ) noexcept;

	// one entry as a panel row: its rank, runners and time as the panel
	// shows them.
	board_row_t entry_row( const leaderboard::board_entry_t& entry, std::int32_t index ) noexcept;

	// the panel's rows: the places from first on, as many as capacity holds,
	// each in its row_window_slot, so a sliding window rebinds only the rows
	// that come into it. first is clamped so the window stays on the board.
	// returns the row count.
	std::size_t build_window( const leaderboard::board_entry_t* entries, std::size_t count, const char* profile, std::int32_t& first, board_row_t* rows, std::size_t capacity ) noexcept;

	// the runner a comparison reads: the first with a demo, else the first
	// the boards may have segments for. null for none.
	const leaderboard::runner_t* demo_runner( const leaderboard::board_entry_t& entry ) noexcept;

	// a runner's video page (#1100): YouTube when they uploaded one (with
	// its start time), else their autorender. false, with an empty buffer,
	// when there is none or an id holds anything but an id's characters.
	bool video_url( const leaderboard::board_entry_t& entry, std::size_t runner, char* buffer, std::size_t size ) noexcept;

	// the board tab's line about the board (#876): "2311 runs on the
	// board", "2311 runs, none of them yours", or "Load a map once to show
	// your place" without a profile. the player's rank itself is the
	// panel's Board rank, shown once.
	void format_rank( std::int32_t rank, std::size_t count, bool known_profile, char* buffer, std::size_t size ) noexcept;

	// the quiet note under the board; empty when it is fresh from the new
	// boards. age is how long ago the answer was fetched, in seconds.
	void format_note( board_status_t status, leaderboard::source_t source, bool have_entries, std::int64_t age, char* buffer, std::size_t size ) noexcept;
}
