#pragma once

#include "progress_bar.h"

#include <cstdint>

namespace p2sr {
	class Client;
}

// how the loading and the boot screen come to the screen while the engine runs no frames, and what the log says of it
// for the game tests.
namespace p2sr::loading {
	// draws and presents the UI now, if a frame is due.
	bool present_screen( void* client );

	// how many presents the UI has traced: a screen's bar steps only once its last step was presented.
	std::uint32_t presents_seen( void* client );

	// what: the map, or "boot". these two only write while the detail lines are on or a game test runs.
	void log_frames( const Client& client, const char* what );
	void log_bar( const Client& client, const char* what, const ProgressBar& bar, std::int64_t gap_us );
}
