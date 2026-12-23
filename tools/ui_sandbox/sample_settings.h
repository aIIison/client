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

	// the feature table's rows (#263) over made-up states: run mode, with
	// hold_fov and shadow_depth_reuse unavailable, or every row available
	// (--available, for the player guide's pictures).
	// no_savestates: a game started without instant savestates (#1019).
	void add_sample_feature_settings( Config& config, settings::FeatureSettings& rows, bool practice = false,
	                                  bool all_available = false, bool no_savestates = false,
	                                  bool challenge_mode = true );

	// the Video page's NVIDIA Reflex and AMD Anti-Lag 2 rows (#1180) as on
	// a pretend GPU: "nvidia" or "amd" has its vendor's path, anything else
	// none; value (off, on or boost) sets the shown row. ui_sandbox only:
	// the client asks the game's own device.
	void add_sample_latency_rows( Config& config, const std::string& gpu, const std::string& value );

	// the mode the feature rows read switches, as Session settings' Switch
	// to Practice does it (#1219).
	void set_sample_practice( bool practice );

	// the tools' Session settings rows (#1102), with a pretend state; in a
	// game without instant savestates their heading offers the restart (#1218).
	void add_sample_tool_rows( settings::SettingsScreen& screen, bool no_savestates = false );
}
