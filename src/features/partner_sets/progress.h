#pragma once

#include "partner_sets.h"

#include <cstdint>
#include <string>

// how the run's demos are doing, as the screens that start it say it.
namespace p2sr::partner_sets {
	// how much of the download is done. each run counts the same: a folder's size isn't known before its files are.
	std::int32_t percent_of( const state_t& state ) noexcept;

	// another number once a screen has something new to say of the demos. asked each frame while one is open.
	std::uint32_t revision_of( const state_t& state ) noexcept;

	// "Run 2 of 5 · 30%", or "5 runs to download · 249.0 MB". failed_levels: how many the last try couldn't get.
	std::string progress_text( const state_t& state, std::size_t failed_levels = 0 );

	// who plays the level: "Led_Astray & Rattlery". empty for no level of the run.
	std::string runners_text( const level_t& level );
}
