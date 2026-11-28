#pragma once

#include "store.h"

#include <array>
#include <cstddef>
#include <cstdint>

// what the main menu shows, built from the store: the Continue card, this
// session and recent PBs. Portable and UI-free, so the tests check it with a
// real store; menu_screen binds it to the UI.
namespace p2sr::menu {
	// one recent PB as RML binds it.
	struct recent_pb_t {
		char m_name[ 64 ];   // the chamber's display name
		char m_time[ 16 ];   // "9.42"
		char m_delta[ 16 ];  // "-0.11"; empty for a first PB
	};

	struct menu_view_t {
		static constexpr std::size_t max_recent{ 3 };

		// Continue: the last chamber played, when there is one.
		bool         m_has_continue;
		char         m_continue_map[ max_store_map ];  // map file to load
		char         m_continue_name[ 64 ];            // "Portal Carousel"
		char         m_continue_detail[ 96 ];          // "Challenge Mode · Chapter 1 · last attempt 2 min ago"
		char         m_pb[ 16 ];                       // "9.42", "-" without one
		char         m_world_record[ 16 ];             // "-" until the leaderboard (#24) feeds it
		char         m_gap[ 16 ];                      // "+0.59", "-" without both times
		bool         m_gap_behind;                     // the gap is positive
		std::int32_t m_attempts;

		// This session.
		std::int32_t m_session_attempts;
		std::int32_t m_session_pbs;
		char         m_play_time[ 16 ];  // "1h 12m"

		// Recent PBs, newest first.
		std::array< recent_pb_t, max_recent > m_recent;
		std::size_t                           m_recent_count;
	};

	// ticks as the menu shows them: hundredths, rounded ("9.42", "1:35.13").
	// matches timer::format_time (#12); kept here until that lands.
	void format_ticks( std::int32_t ticks, char* buffer, std::size_t size ) noexcept;

	// "just now", "2 min ago", "3 h ago", "yesterday", "5 days ago".
	void format_ago( std::int64_t seconds, char* buffer, std::size_t size ) noexcept;

	// "45s", "12m", "1h 12m".
	void format_play_time( std::int64_t seconds, char* buffer, std::size_t size ) noexcept;

	// fills the view from the store. last_map is the chamber Continue offers
	// (empty for none); now is the current unix time, for "2 min ago".
	// world_record_ticks is no_time until the leaderboard provides it.
	void build_view( const Store& store, const char* last_map, std::int64_t now, std::int32_t world_record_ticks, menu_view_t& view );
}
