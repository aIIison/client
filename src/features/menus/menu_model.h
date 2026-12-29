#pragma once

#include "challenge_mode/cm_model.h"
#include "store.h"

#include <cstddef>
#include <cstdint>

// what the main menu shows of the chamber played last, built from the store and the boards.
// Free of the UI, so the tests check it with a real store; menu_screen binds it.
namespace p2sr::menu {
	struct menu_view_t {
		// Resume: the last chamber played, when there is one.
		bool m_has_continue;
		char m_continue_map[ max_store_map ];  // map file to load
		char m_continue_name[ 64 ];            // "Portal Carousel"
		char m_pb[ 16 ];                       // "9.42", "—" without one
		char m_world_record[ 16 ];             // "—" while the boards don't know it
		char m_gap[ 16 ];                      // "+0.59", "—" without both times
		char m_rank[ 16 ];                     // the player's place on its board, "#81", "" without one
	};

	// fills the view. last_map is the chamber to resume (empty for none), board what the boards know of it.
	void build_view( const Store& store, const char* last_map, const cm::board_entry_t& board, menu_view_t& view );
}
