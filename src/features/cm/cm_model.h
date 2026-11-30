#pragma once

#include "attempts/attempts.h"
#include "cm_maps.h"
#include "coop_logic.h"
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

	// a search can match every chamber.
	inline constexpr std::size_t max_rows{ cm_map_count };

	// the reset segments the detail panel lists.
	inline constexpr std::size_t max_reset_rows{ 8 };

	// what the boards know about a chamber.
	struct board_entry_t {
		std::int32_t m_world_record_ticks;  // no_time when unknown
		std::int32_t m_rank;                // the player's place; 0 when unranked
	};

	// the boards' answer for a map; false (or a null lookup) shows "—".
	struct board_source_t {
		bool ( *m_lookup )( void* context, const char* map, board_entry_t& entry );
		void* m_context;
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
		char                                           m_median[ 64 ];  // "Median 10.58 · highlighted bar is your PB"
		std::array< bar_t, attempts::max_graph_bars >  m_bars;
		std::size_t                                    m_bar_count;
		char                                           m_session[ 64 ];  // "This session 7/12 · 58% · best 9.80"
		std::array< hud::reset_row_t, max_reset_rows > m_resets;
		std::size_t                                    m_reset_count;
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

	// the sum of PBs (only when every chamber has one) and the completed count.
	void build_summary( const Store& store, std::size_t chapter, summary_t& summary );

	// the panel for a chamber (into cm_maps): PB, the boards' numbers, the
	// last finished attempts from the history graph (3.2) and this session's
	// attempts in the current mode. session may be null.
	void build_detail( const Store& store, const attempts::SessionStats* session, bool practice, std::int32_t index, const board_source_t& board, detail_t& detail );

	// a coop map (mp_coop_*): it never starts in single player (#168).
	bool coop_map( const char* map ) noexcept;

	// a coop map starts only as the host of a coop session whose partner is
	// there and known (splitscreen counts). a guest can't start maps, and an
	// unknown partner may not have joined yet.
	bool coop_partner_ready( coop_role_t role, coop_partner_t partner ) noexcept;

	// what the browser shows on a coop chamber without a partner; the coop
	// lobby (#143) replaces it.
	inline constexpr const char* partner_needed_text{ "A partner is needed: coop lobby coming soon" };
}
