#pragma once

#include "config.h"

// fake settings for ui_sandbox --settings: a few client areas and a pretend
// mod, covering every setting type, so the settings screen can be used
// without the game.
namespace p2sr::sandbox {
	void add_sample_settings( Config& config );
}
