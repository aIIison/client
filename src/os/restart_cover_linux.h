#pragma once

#include <string>

// the restart's cover window on Linux, for the boot step's log only. everything else is in restart_cover.h.
namespace p2sr::os {
	// why open_restart_cover didn't show the cover the old game asked for; empty when it did, or nobody asked.
	const std::string& restart_cover_problem( ) noexcept;
}
