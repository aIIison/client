#pragma once

#include "exported.h"
#include "game_modules.h"

namespace p2sr::sdk {

	// the engine's clock, in seconds (docs/re/latency.md).
	inline constexpr Exported< Free< double( ) > > Plat_FloatTime{ tier0, "Plat_FloatTime" };

}
