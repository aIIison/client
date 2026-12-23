#pragma once

namespace p2sr {
	struct portal2_modules_t;
}

namespace p2sr::game {

	// each area that hooks has a signature struct of its own in <area>/<area>_signatures.h, filled per OS in
	// <area>/signatures_windows.cpp and <area>/signatures_linux.cpp, so parallel tasks never edit the same file.
	struct engine_signatures_t;
	struct platform_signatures_t;
	struct fixes_signatures_t;
	struct frontend_signatures_t;

	// everything the client knows about one supported game: its name and each area's signatures for the running OS.
	// features read the active one, game::active( )->area->field, so they never know which game or OS is running. only
	// Portal 2 is there; another game would be one more profile_t with area structs of its own.
	struct profile_t {
		const char*                  name;
		const engine_signatures_t*   engine;
		const platform_signatures_t* platform;
		const fixes_signatures_t*    fixes;
		const frontend_signatures_t* frontend;
	};

	// ClientFrameStage_t values of the public SDK, the same in every game.
	inline constexpr int frame_stage_net_update_start{ 1 };
	inline constexpr int frame_stage_net_update_end{ 4 };

	// tells the running game from its loaded client module and makes it active; null when no profile matches.
	const profile_t* detect( const portal2_modules_t& modules ) noexcept;

	// the active game; null until detect( ) finds one.
	const profile_t* active( ) noexcept;

	// Portal 2's profile, whether it is the active game or not.
	const profile_t& portal2( ) noexcept;

}
