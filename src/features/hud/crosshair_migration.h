#pragma once

#include "config.h"

#include <cstdint>

// the crosshair's settings before the one compact set, folded once into the ones
// that hold them now, so no player loses a setup. values by place move with
// them: a place any old setting had a value at gets what its values there make.
// then the old settings are reset, so they leave the files.
// game thread; pure on the Config, for the tests.
namespace p2sr::crosshair {
	// the version the settings are at once folded; the version setting
	// holds it.
	inline constexpr std::int32_t settings_version{ 2 };

	// folds the old settings into the new ones; true when it ran. every setting it
	// names must be added: a fold with one missing is skipped. a choice the Config
	// refuses (a picture no longer in the folder) keeps the setting's own value.
	// picture_width: a crosshair picture's width by name, 0 when it can't be read;
	// null: none can.
	using picture_width_fn = std::int32_t ( * )( void* context, const char* name );
	bool migrate_settings( Config& config, picture_width_fn picture_width = nullptr, void* context = nullptr );
}
