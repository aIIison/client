#pragma once

#include "run/attempts.h"
#include "cm_maps.h"
#include "bridge/coop_logic.h"
#include "game_state.h"
#include "hud/hud.h"
#include "store.h"

#include <array>
#include <cstddef>
#include <cstdint>

// what the challenge mode browser shows (docs/mockups/challengemode.png),
// built from the store: the chamber table of a chapter or a search, the
// chapter's sum of PBs and the detail panel of one chamber. Portable and
// UI-free, so the tests check it with a real store; cm_screen binds it to
// the UI. Built when the store or the chapter changes, never per frame.
namespace p2sr::cm {
	// single player chapters first, then the coop courses (cm_chapters).
	inline constexpr std::size_t chapter_count{ sizeof( cm_chapters ) / sizeof( cm_chapters[ 0 ] ) };

	// a chamber's place in its chapter or course (into cm_maps), from 1; 0
	// for an index out of range.
	std::uint32_t chamber_number( std::size_t index ) noexcept;

	// a chamber's place (into cm_maps): "Chamber 02 · Chapter 1"; empty for
	// an index out of range.
	void format_eyebrow( std::int32_t index, char* buffer, std::size_t size ) noexcept;

	// whether the chamber is in the chapter (into cm_chapters).
	bool in_chapter( const cm_map_t& map, std::size_t chapter ) noexcept;

	// a search can match every chamber.
	inline constexpr std::size_t max_rows{ cm_map_count };

	// the reset segments the detail panel lists.
	inline constexpr std::size_t max_reset_rows{ 8 };

	// the PB history rows the detail panel lists.
	inline constexpr std::size_t max_history_rows{ 6 };

	// the board and local PB histories merged: at most this many of each.
	inline constexpr std::size_t max_history_sources{ 64 };

	// what the boards know about a chamber. the player's own board time is
	// the store's (chamber_stats_t::m_board_pb_ticks).
	struct board_entry_t {
		std::int32_t m_world_record_ticks;  // no_time when unknown
		std::int32_t m_rank;                // the player's place; 0 when unranked
	};

	// one PB of a chamber's history: a board run, a run set with the client,
	// or both when they are the same time.
	struct pb_record_t {
		std::int32_t m_ticks;
		std::int64_t m_set_at;  // unix seconds
		bool         m_board;
		bool         m_local;
	};

	// where the PB shown comes from.
	enum class pb_source_t : std::uint8_t {
		none,
		local,  // set with the client, better than the board time (or no board time)
		board,  // the board time, better than any local run
		both,   // the same time on the board and set with the client
	};

	// one row of the detail panel's PB history.
	struct history_row_t {
		char m_time[ 16 ];
		char m_date[ 24 ];    // "2026-11-29 14:03" UTC
		char m_source[ 16 ];  // "Board", "Client", "Board, client"
	};

	// the boards' answer for a map; false (or a null lookup) shows "—".
	// history gives the player's board PBs of the map, newest first; null
	// leaves only the local ones.
	struct board_source_t {
		bool ( *m_lookup )( void* context, const char* map, board_entry_t& entry );
		void* m_context;
		std::size_t ( *m_history )( void* context, const char* map, pb_record_t* records, std::size_t capacity );
	};

	// one chamber row, as RML binds it.
	struct chamber_row_t {
		std::int32_t m_index;        // into cm_maps
		char         m_number[ 4 ];  // "02", its place in its chapter
		char         m_name[ 48 ];
		char         m_pb[ 16 ];            // "9.42", "—" without one
		char         m_world_record[ 16 ];  // "—" while the boards don't know it
		char         m_gap[ 16 ];           // "+0.59", "—" without both times
		bool         m_has_pb;
		bool         m_has_gap;
		bool         m_gap_behind;
		std::int32_t m_attempts;
	};

	// one shared dropdown row (chapter selection or split comparison).
	struct choice_row_t {
		std::int32_t m_id;           // the dropdown owner
		char         m_value[ 64 ];  // its current entry's label
		std::int32_t m_entry;        // its current entry; -1 for none
	};

	// one chapter pill.
	struct chapter_tab_t {
		std::int32_t m_index;  // into cm_chapters
		char         m_label[ 4 ];
	};

	// one bar of the attempt history, in dp as the mockup draws it.
	struct bar_t {
		std::int32_t m_height;
		bool         m_pb;
	};

	// the chapter's line next to the pills.
	struct summary_t {
		char m_sum[ 16 ];        // "1:35.13" when every chamber has a PB, else "—"
		char m_completed[ 16 ];  // "8 / 9"
	};

	// the selected chamber's panel.
	struct detail_t {
		std::int32_t                                   m_index;          // into cm_maps; -1 for none
		char                                           m_eyebrow[ 48 ];  // "Chamber 02 · Chapter 1"
		char                                           m_name[ 48 ];
		char                                           m_pb[ 16 ];
		char                                           m_world_record[ 16 ];
		char                                           m_gap[ 16 ];
		char                                           m_rank[ 16 ];  // "#142", "—"
		bool                                           m_has_pb;
		bool                                           m_has_gap;
		bool                                           m_gap_behind;
		char                                           m_median[ 64 ];  // "Median 10.58 · highlighted bar is your PB"; empty without history
		std::array< bar_t, attempts::max_graph_bars >  m_bars;
		std::size_t                                    m_bar_count;
		char                                           m_session[ 64 ];  // "This session 7/12 · 58% · best 9.80"; empty for a chamber never finished
		std::array< hud::reset_row_t, max_reset_rows > m_resets;
		std::size_t                                    m_reset_count;
		pb_source_t                                    m_pb_source;
		char                                           m_pb_note[ 48 ];  // "From the boards", "Set with the client"; empty without a PB
		std::array< history_row_t, max_history_rows >  m_history;
		std::size_t                                    m_history_count;
	};

	// the chapter's title line: "Chapter 1 · The Courtesy Call",
	// "Coop course 2 · Mass and Velocity"; for a search, how many matched.
	void format_subtitle( std::size_t chapter, const char* search, std::size_t matches, char* buffer, std::size_t size ) noexcept;

	// the first chapter (into cm_chapters) the map is in; 0 for an unknown map.
	std::size_t chapter_of( const char* map ) noexcept;

	// the chamber's index in cm_maps; -1 for an unknown map.
	std::int32_t map_index( const char* map ) noexcept;

	// the chapter's chambers in game order, or with a search, every chamber
	// whose name holds it (ignoring case) across every chapter. returns the
	// row count.
	std::size_t build_rows( const Store& store, std::size_t chapter, const char* search, const board_source_t& board, chamber_row_t* rows, std::size_t capacity );

	// the pills: single player chapters, then the coop courses.
	void build_tabs( std::array< chapter_tab_t, chapter_count >& tabs ) noexcept;

	// where the PB the store gives a chamber (the better of the local and
	// the board time) comes from. a tie is the same run.
	pb_source_t pb_source( const chamber_stats_t& stats ) noexcept;

	// a chamber's PB history: the store's PBs (newest first; the rows it
	// imported from the boards count as board runs, #523) and the board's
	// (newest first) merged, newest first, each
	// time once. a board run and a local PB of the same time are one run,
	// dated when it was first seen. a local PB slower than a board time set
	// before it never was the PB (#360) and is left out. returns the record
	// count.
	std::size_t merge_history( const pb_t* local, std::size_t local_count, const pb_record_t* board, std::size_t board_count, pb_record_t* out, std::size_t capacity ) noexcept;

	// the sum of PBs (only when every chamber has one) and the completed
	// count, with each chamber's PB as the store gives it.
	void build_summary( const Store& store, std::size_t chapter, summary_t& summary );

	// the panel for a chamber (into cm_maps): PB and where it comes from,
	// the boards' numbers, the merged PB history, the last finished
	// attempts from the history graph (3.2) and this session's attempts in
	// the current mode. session may be null.
	void build_detail( const Store& store, const attempts::SessionStats* session, bool practice, std::int32_t index, const board_source_t& board, detail_t& detail );

	// a coop map (mp_coop_*): it never starts in single player (#168).
	bool coop_map( const char* map ) noexcept;

	// a coop map starts only as the host of a coop session whose partner is
	// there and known (splitscreen counts). a guest can't start maps, and an
	// unknown partner may not have joined yet.
	bool coop_partner_ready( coop_role_t role, coop_partner_t partner ) noexcept;

	// a coop map from the Practice screen outside any coop session starts
	// as Solo Co-op (#770): a splitscreen game of its own, like the
	// Fullgame screen's (#401). in a session the host starts it with the
	// partner (coop_partner_ready), and a guest can't, as before.
	bool practice_solo_coop( const char* map, coop_role_t role ) noexcept;

	// whether a level start in map clears the match session's cheat mark
	// (docs/re/coop.md): in run mode with the server's sv_cheats at 0, for a
	// coop host (#849) and for single player challenge mode (#1643), the only
	// single player levels whose end sends a result. a guest and a demo don't
	// run the server the mark counts for; m_server_visible can't tell yet, as
	// the server's first tick comes after a single player level start.
	bool clears_cheat_mark( run_mode_t mode, const game_state_t& state, const char* map, std::int32_t sv_cheats ) noexcept;

	// what it says when the coop lobby can't open (its row is off, or it
	// isn't connected to the game; p2sr_status says why).
	inline constexpr const char* lobby_unavailable_text{ "A partner is needed, and the coop lobby isn't available: start coop from the game's own menu" };
}
