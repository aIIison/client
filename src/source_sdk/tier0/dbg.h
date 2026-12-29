#pragma once

#include "exported.h"
#include "game_modules.h"

// tier0's prints to the console.
namespace p2sr::sdk {

	inline Export< void( const char* format, ... ) > Msg{ tier0, "Msg" };

}
