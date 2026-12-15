#pragma once

#include "number_steps.h"

// the step policy of each number row a player steps (#1172): a Settings row
// by its setting's name, a game option by its cvar, in the units the row
// shows (a volume's percent, not its 0 to 1). A row not named here steps
// automatically (number_steps.h): fixed for a short range, else scaled.
// Settings, Game options and custom actions' steps all read it, so a row
// steps the same wherever it shows.
namespace p2sr::settings {
	// the window heights the crosshair size row's - and + walk (#788): 0
	// (stock), then common screen heights.
	inline constexpr double window_heights[]{ 0, 480, 720, 768, 900, 1080, 1200, 1440, 1600, 2160, 2880, 4320 };

	// the demo cache sizes, in MB, its row walks: powers of two.
	inline constexpr double cache_sizes[]{ 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768, 65536 };

	// the row's policy; automatic for any row not named, or null.
	step_policy_t row_steps( const char* row ) noexcept;
}
