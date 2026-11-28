#pragma once

#include <cstdint>
#include <ctime>

namespace p2sr {
	// the wall clock in seconds since 1970-01-01 UTC, for the times the store,
	// demos and the menu keep.
	inline std::int64_t unix_time( ) noexcept {
		return static_cast< std::int64_t >( std::time( nullptr ) );
	}
}
