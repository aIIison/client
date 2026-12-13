#pragma once

#include "config.h"
#include "settings/feature_settings.h"
#include "settings/settings_screen.h"

// fake settings for ui_sandbox --settings: a few client areas and a pretend
// mod, covering every setting type, so the settings screen can be used
// without the game.
namespace p2sr::sandbox {
	void add_sample_settings( Config& config );

	// the feature table's rows (#263) over made-up states: run mode, with
	// hold_fov and shadow_depth_reuse unavailable.
	void add_sample_feature_settings( Config& config, settings::FeatureSettings& rows, bool practice = false );
	// the tools' Session settings rows (#1102), with a pretend state.
	void add_sample_tool_rows( settings::SettingsScreen& screen );
}
