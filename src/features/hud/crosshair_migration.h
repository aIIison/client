#pragma once

#include "config.h"

#include <cstdint>

// the crosshair's settings before the one compact set, folded once into the ones
// that hold them now, so no player loses a setup: the centre dot and the
// crosshair picture into the crosshair style, the opacity into the colour
// (#RRGGBBAA), hiding the portal indicator and its picture set into the
// portal indicator style, the thickness onto its 0.5 steps, the size mode
// and crosshair_scale's window height (which scaled the custom crosshair)
// into Scale with resolution, and that window height (or a picture's
// width) into crosshair_pixels' size, the same look. Values by place move
// with them: a place any of a style's old settings had gets the style its
// values there make. Then the old settings are reset, so they leave the
// files. Game thread; pure on the Config, for the tests.
namespace p2sr::crosshair {
	// the version the settings are at once folded; the version setting
	// holds it.
	inline constexpr std::int32_t settings_version{ 2 };

	// folds the old settings into the new ones, once: nothing while the
	// version setting is at settings_version. Every setting it names must be
	// added (the old ones as hidden state settings); a fold with one missing
	// is skipped. Choices the Config refuses (a picture no longer in the
	// folder) keep the setting's own value. picture_width gives a crosshair
	// picture's width by name, 0 when it can't be read; null: none can.
	// true when it ran.
	using picture_width_fn = std::int32_t ( * )( void* context, const char* name );
	bool migrate_settings( Config& config, picture_width_fn picture_width = nullptr, void* context = nullptr );
}
