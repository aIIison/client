#pragma once

#include "snapshot_memory.h"

#include <cstddef>

// arrays in pages of their own. a savestate's bookkeeping lives in them: the
// arena is part of what it copies, and the C library's heap may be locked by
// a stopped thread.
namespace p2sr::savestates {

	// zeroed; null when out of memory.
	template < typename value_t >
	value_t* allocate_array( std::size_t count ) noexcept {
		return static_cast< value_t* >( os::allocate_pages( count * sizeof( value_t ), os::protection_t::read_write ) );
	}

	// count: as it was allocated. sets array to null.
	template < typename value_t >
	void free_array( value_t*& array, std::size_t count ) noexcept {
		if( array )
			os::free_pages( array, count * sizeof( value_t ) );

		array = nullptr;
	}

}
