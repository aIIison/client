#pragma once

#include "store.h"

#include <array>
#include <cstddef>
#include <cstdint>

// what the main menu shows, built from the store: the Continue card, this
// session and recent PBs. Portable and UI-free, so the tests check it with a
// real store; menu_screen binds it to the UI.
namespace p2sr::menu {
	// one recent PB as RML binds it: the chamber's newest, one row per
	// chamber.
	struct recent_pb_t {
		std::int32_t m_index;                 // its place in the list, for a click
		char         m_map[ max_store_map ];  // map file, which a click opens
		char         m_name[ 64 ];            // the chamber's display name
		char         m_number[ 4 ];           // "02", its place in its chapter as the CM browser shows it; empty off CM
		char         m_ago[ 24 ];             // when it was set: "2 h ago"
		char         m_time[ 16 ];            // "9.42"
		char         m_delta[ 16 ];           // "-0.11"; empty for a first PB
	};

	struct menu_view_t {
		static constexpr std::size_t max_recent{ 3 };

		// Continue: the last chamber played, when there is one.
		bool         m_has_continue;
		char         m_continue_map[ max_store_map ];  // map file to load
		char         m_continue_name[ 64 ];            // "Portal Carousel"
		char         m_continue_detail[ 96 ];          // "Challenge mode · Chapter 1 · last attempt 2 min ago"
		char         m_pb[ 16 ];                       // "9.42", "—" without one
		char         m_world_record[ 16 ];             // "—" while the boards don't know it
		char         m_gap[ 16 ];                      // "+0.59", "—" without both times
		bool         m_gap_behind;                     // the gap is positive
		std::int32_t m_attempts;

		// This session.
		std::int32_t m_session_attempts;
		std::int32_t m_session_pbs;
		char         m_play_time[ 16 ];  // "1 h 12 min"

		// Recent PBs, newest first, one per chamber.
		std::array< recent_pb_t, max_recent > m_recent;
		std::size_t                           m_recent_count;
	};

	// fills the view from the store. last_map is the chamber Continue offers
	// (empty for none); now is the current unix time, for "2 min ago".
	// world_record_ticks is the boards' world record, no_time when unknown.
	void build_view( const Store& store, const char* last_map, std::int64_t now, std::int32_t world_record_ticks,
	                 menu_view_t& view );
}
