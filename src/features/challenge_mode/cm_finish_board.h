#pragma once

#include "boards/board_panel.h"
#include "cm_model.h"
#include "config.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// the finish screen's board: the places on it, the rows in view, and the PB
// history's bars.
namespace p2sr::cm {
	// Settings, Leaderboards: where the board opens.
	const setting_info_t& board_start_setting( ) noexcept;

	// one place on the board. only the places in view get text and pictures
	// (finish_row). a negative entry is a time that is only on this computer.
	struct finish_place_t {
		std::int32_t  m_entry;
		std::int32_t  m_ticks;
		std::int32_t  m_rank;
		std::uint64_t m_profile;
		bool          m_you;
		bool          m_friend;
		int           m_side;
	};

	struct finish_list_t {
		std::vector< finish_place_t > m_places;
		std::int32_t                  m_own{ -1 };
		std::int32_t                  m_global_rank{ };
		bool                          m_has_friends{ };
	};

	// the places in order, with the player's own where it belongs: their local
	// PB (pb) when it beats their entry, else that entry. sorted_ids are their
	// friends' SteamID64s; friends_only leaves everyone else out.
	void build_finish_list( finish_list_t& list, const std::vector< leaderboard::board_entry_t >& entries,
	                        const char* profile, const std::vector< std::uint64_t >& sorted_ids, std::int32_t pb,
	                        bool friends_only );

	// one place of the finish board, as RML binds it.
	struct finish_board_row_t {
		char          m_rank[ 8 ];                              // "#12"; "—" for a run whose place isn't known
		char          m_name[ 2 * leaderboard::max_name + 4 ];  // "i spider", "a & b" for coop
		char          m_time[ 16 ];
		std::int32_t  m_ticks;
		char          m_gap[ 16 ];
		bool          m_has_gap;
		bool          m_gap_behind;  // slower than the PB
		std::uint64_t m_profile;
		std::int64_t  m_demo;
		char          m_avatar[ 48 ];
		bool          m_friends[ 2 ];        // coop: each player is a Steam friend
		std::uint64_t m_ids[ 2 ];            // coop: each player's SteamID64; 0 when unknown
		char          m_avatars[ 2 ][ 48 ];  // coop: each player's picture (ui_images source); empty until it loads
		bool          m_you;                 // the player's own board run, or this run
		bool          m_run;                 // this run, which is not on the board yet
		bool          m_friend;
		bool          m_has_demo;
		bool          m_can_compare;  // on the board, so its splits can be raced
		bool          m_compared;     // the timer's splits compare against it
		bool          m_coop;
		bool          m_roles;
		char          m_runners[ 2 ][ leaderboard::max_name ];
		bool          m_has_runner_demo[ 2 ];
		std::int64_t  m_runner_demo[ 2 ];
		std::int32_t  m_entry;  // into the board's entries; -1 for a local PB
		std::int32_t  m_place;  // its place in the list, as the board cursor counts
	};

	// one bar of the PB history's sparkline.
	struct finish_bar_t {
		std::int32_t m_height;  // percent of the sparkline's height
		bool         m_pb;      // the newest PB
		char         m_time[ 16 ];
	};

	inline constexpr std::size_t max_finish_board_rows{ 24 };

	// a place as the board shows it; pb is what its gap is measured to.
	finish_board_row_t finish_row( const finish_place_t&                            place,
	                               const std::vector< leaderboard::board_entry_t >& entries, std::int32_t pb ) noexcept;

	// the sparkline of a chamber's PB history (records newest first, as merge_history gives them): one bar per PB,
	// oldest first, as tall (in percent of the sparkline) as its time against the others, with the time, the newest
	// one marked. returns the bar count.
	std::size_t build_pb_bars( const pb_record_t* records, std::size_t count, finish_bar_t* bars,
	                           std::size_t capacity ) noexcept;

	// the bars at most.
	inline constexpr std::size_t max_pb_bars{ 8 };
}
