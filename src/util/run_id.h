#pragma once

#include <array>
#include <cstdint>

namespace p2sr {
	// which run a demo belongs to: random bytes, the same in every demo of the run. all zeros: none.
	using run_id_t = std::array< std::uint8_t, 16 >;

	// a new run's. never zeros.
	run_id_t new_run_id( );
}
