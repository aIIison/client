#pragma once

#include "elements/number_steps.h"

// how far each number row steps: a Settings row by its setting's name, a game option by its cvar,
// in the units the row shows. a row not named here steps automatically (number_steps.h). every page
// reads this, so a row steps the same wherever it shows.
namespace p2sr::settings {
	// the demo cache sizes, in MB, its row walks: powers of two.
	inline constexpr double cache_sizes[]{ 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768, 65536 };

	// a crosshair's arm length and gap, and its thickness, in pixels: exact where crosshairs are, wide above.
	inline constexpr double crosshair_lengths[]{ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 14, 16, 20, 24, 32, 48, 64 };
	inline constexpr double crosshair_thicknesses[]{ 0.5, 1, 1.5, 2, 2.5, 3, 4, 5, 6, 8, 10, 12, 16 };

	// the light Fullbright adds: a little is enough.
	inline constexpr double fullbright_steps[]{ 0,   0.01, 0.02, 0.03, 0.04, 0.05, 0.06, 0.08,
	                                            0.1, 0.15, 0.2,  0.3,  0.4,  0.5,  0.75, 1 };

	// the practice timescale's: fine in slow motion, wide above normal speed.
	inline constexpr double timescales[]{ 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0, 1.5, 2.0, 3.0, 5.0, 10.0 };

	// the row's policy; automatic for any row not named, or null.
	step_policy_t row_steps( const char* row ) noexcept;
}
