#pragma once

namespace p2sr {
	struct portal2_modules_t;
}

namespace p2sr::game {

	// each hooking area declares its own signature struct in
	// <area>/<area>_signatures.h and fills it per OS in
	// <area>/signatures_windows.cpp and <area>/signatures_linux.cpp, so
	// parallel tasks never edit the same signature file.
	struct engine_signatures_t;
	struct platform_signatures_t;
	struct fixes_signatures_t;
	struct frontend_signatures_t;

	// everything the client knows about one supported game: its name and each
	// area's signatures for the running OS. features read the active game
	// through game::active( )->area->field, so they never know which game or
	// OS is running. only Portal 2 ships; another game would be one more
	// profile_t pointing at its own area structs.
	struct profile_t {
		const char*                  name;
		const engine_signatures_t*   engine;
		const platform_signatures_t* platform;
		const fixes_signatures_t*    fixes;
		const frontend_signatures_t* frontend;
	};

	// public SDK ABI values that never differ between games.
	inline constexpr int frame_stage_net_update_start{ 1 };
	inline constexpr int frame_stage_net_update_end{ 4 };
	inline constexpr int paint_mode_ui_panels{ 1 << 0 };

	// identify the running game from the loaded client module and make it
	// active. returns null when no profile matches.
	const profile_t* detect( const portal2_modules_t& modules ) noexcept;

	// the active game; null before detect succeeds.
	const profile_t* active( ) noexcept;

	// the built-in profiles, for tests and install-time probing.
	const profile_t& portal2( ) noexcept;

}
