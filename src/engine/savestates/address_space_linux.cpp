#include "address_space.h"

// the Linux engine reserves nothing itself: no module of it imports mmap, so
// all its memory comes from the C library's allocator.
namespace p2sr::savestates::address_space {

	bool install( const char* ) {
		return true;
	}

	bool installed( ) noexcept {
		return true;
	}

	std::size_t reservations( reservation_t*, std::size_t ) {
		return 0;
	}

	bool overflowed( ) noexcept {
		return false;
	}

}
