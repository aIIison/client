#pragma once

#include "text.h"

// the maps of the game's workshop folder.
namespace p2sr {
	// by its name as the game has it: "workshop/<number>/<file>", in any case.
	inline bool workshop_map( const char* map ) noexcept {
		return starts_without_case( map, "workshop/" );
	}
}
