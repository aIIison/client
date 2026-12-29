#pragma once

#include <cstddef>
#include <cstdint>

// what a savestate copies besides the arena: the writable sections of the game's modules, and the committed pages of
// the memory the engine reserves itself (address_space.h).
// adapted from ChocolateLoading (MIT, Copyright (c) 2026 Blenderiste09; see THIRD_PARTY_NOTICES.md).
namespace p2sr::savestates::segments {

	// one run of memory, and where its copy is in the store. m_allocation is
	// the reservation it belongs to, 0 for a module's section.
	struct segment_t {
		std::uintptr_t m_address;
		std::uintptr_t m_allocation;
		std::size_t    m_offset;
		std::size_t    m_size;
	};

	inline constexpr std::size_t max_module_sections{ 96 };
	inline constexpr std::size_t max_reserved_runs{ 8192 };
	inline constexpr std::size_t max_segments{ max_module_sections + max_reserved_runs };

	// look up the writable sections of the modules, a space separated list.
	void find_module_sections( const char* modules );

	// the size of all segments as they are now.
	std::size_t bytes( );

	// where a savestate's segments go: up to max_segments of them, between
	// two offsets of its store.
	struct layout_t {
		segment_t*  m_segments;
		std::size_t m_count;
		std::size_t m_module_count;  // the first ones are the modules'
	};

	// lay the segments out in the store from offset to store_size. runs while
	// the other threads are stopped. false when they don't all fit.
	bool lay_out( layout_t& layout, std::size_t offset, std::size_t store_size );

	// whether every module section can be copied back. a heap that goes back without
	// them leaves the game with pointers into nothing.
	bool modules_writable( const layout_t& layout );

	// makes a segment behind the modules' ready to be copied back: pages its
	// owner decommitted since the save are committed again, because the restored
	// owner believes they are. false when its memory is gone or was made read-only.
	bool make_restorable( const segment_t& segment );

}
