#pragma once

#include "config.h"

#include <cstdint>

// the crosshair's settings before #1415, folded once into the ones that hold
// them now, so no player loses a setup: the centre dot and the crosshair
// picture into the crosshair style, the opacity into the colour
// (#RRGGBBAA), hiding the portal indicator and its picture set into the
// portal indicator style, and crosshair_scale's window height (which
// scaled the custom crosshair) into the size mode. Values by place move
// with them: a place any of a style's old settings had gets the style its
// values there make. Then the old settings are reset, so they leave the
// files. Game thread; pure on the Config, for the tests.
namespace p2sr::crosshair {
	// the version the settings are at once folded; the version setting
	// holds it.
	inline constexpr std::int32_t settings_version{ 1 };

	// folds the old settings into the new ones, once: nothing while the
	// version setting is at settings_version. Every setting it names must be
	// added (the old ones as hidden state settings); a missing one is
	// skipped, and the crosshair_scale row, read only, may be missing.
	// Choices the Config refuses (a picture no longer in the folder) keep
	// the setting's own value. true when it ran.
	bool migrate_settings( Config& config );
}
