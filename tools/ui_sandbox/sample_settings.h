#pragma once

#include "config.h"
#include "settings/feature_settings.h"
#include "settings/settings_screen.h"

#include <string>

// fake settings for ui_sandbox --settings: a few client areas and a pretend
// mod, covering every setting type, so the settings screen can be used
// without the game.
namespace p2sr::sandbox {
	void add_sample_settings( Config& config );

	// the feature table's rows over made-up states: run mode, with hold_fov and shadow_depth_reuse unavailable, or
	// every row available (--available, for the player guide's pictures). no_savestates: a game started without
	// instant savestates.
	void add_sample_feature_settings( Config& config, settings::FeatureSettings& rows, bool practice = false,
	                                  bool all_available = false, bool no_savestates = false,
	                                  bool challenge_mode = true );

	// Video's NVIDIA Reflex and AMD Anti-Lag 2 rows as on a pretend GPU: "nvidia" or "amd" has its vendor's
	// path, anything else none; value (off, on or boost) sets the shown row. ui_sandbox only: the client asks the
	// game's own device.
	void add_sample_latency_rows( Config& config, const std::string& gpu, const std::string& value );

	// the mode the feature rows read switches, as Session settings' Switch
	// to Practice does it.
	void set_sample_practice( bool practice );

	// the tools' rows with buttons, with a pretend state.
	void add_sample_tool_rows( settings::SettingsScreen& screen );

	// the boards account's row in a state: unlinked, sar (SourceAutoRecord has a key), waiting, checking, linked, named
	// (linked, with the player's name known), unreached or refused.
	void add_sample_account_row( settings::SettingsScreen& screen, const std::string& state );
}
