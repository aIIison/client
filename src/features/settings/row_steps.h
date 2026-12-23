#pragma once

#include "elements/number_steps.h"

// how far each number row steps: a Settings row by its setting's name, a game option by its cvar,
// in the units the row shows. a row not named here steps automatically (number_steps.h). every page
// reads this, so a row steps the same wherever it shows.
namespace p2sr::settings {
	// the demo cache sizes, in MB, its row walks: powers of two.
	inline constexpr double cache_sizes[]{ 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768, 65536 };

	// the row's policy; automatic for any row not named, or null.
	step_policy_t row_steps( const char* row ) noexcept;
}
