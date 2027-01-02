#pragma once

#include "config.h"

#include <cstdint>
#include <string>

// the settings from before the one compact set (version 2) and before the game's look was a style (version 3), folded
// once into today's, so no player loses a setup. a place where an old setting had a value gets what those make there.
// the old ones are then reset and leave the files. game thread.
namespace p2sr::crosshair {
	// the version the settings are at once folded; the version setting
	// holds it.
	inline constexpr std::int32_t settings_version{ 3 };

	// folds the old settings into the new ones; true when it ran. every setting it names must be added: a fold with
	// one missing is skipped. a choice the Config refuses (a picture no longer in the folder) keeps the setting's own
	// value. pictures: the folder the crosshair pictures are in, whose widths count; empty for none.
	bool migrate_settings( Config& config, const std::string& pictures );
}
