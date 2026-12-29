#pragma once

#include <cstddef>
#include <cstdint>

// copies between the game's memory and a savestate's store (page-file backed
// memory, os::create_store). one job at a time, on the game thread. adapted
// from ChocolateLoading (MIT, Copyright (c) 2026 Blenderiste09; see THIRD_PARTY_NOTICES.md).
namespace p2sr::savestates::store_copy {

	// list memory for the next job, with its offset in the store. false when
	// the list is full.
	bool add( std::uintptr_t address, std::size_t offset, std::size_t size );

	// copy everything listed to the store, or back from it, over several
	// cores. false when a part couldn't be copied.
	bool write_listed( void* store );
	bool read_listed( void* store );

	// a part of a store that stays mapped, so that reading it back again and
	// again costs no page faults.
	struct view_t {
		std::uint8_t* m_data;
		std::size_t   m_offset;  // where in the store it starts
	};

	// map [offset, end) of the store. m_data is null when that failed.
	view_t map( void* store, std::size_t offset, std::size_t end );
	void   unmap( view_t& view );

	// read_listed, out of a view that covers everything listed.
	bool read_listed( const view_t& view );

	// small reads one after another, through a window that slides over the
	// store. close_window once they are done.
	bool read( void* store, std::size_t store_size, std::size_t offset, std::uintptr_t address, std::size_t size );
	void close_window( );

}
