#pragma once

namespace p2sr {
	struct portal2_modules_t;
}

// which game runs. only Portal 2 is known: every declaration of the game's functions (src/source_sdk/) is of its files.
namespace p2sr::game {

	// tells the running game from its loaded client module; false when it isn't Portal 2.
	bool detect( const portal2_modules_t& modules ) noexcept;

	// whether detect( ) has found Portal 2.
	bool active( ) noexcept;

}
