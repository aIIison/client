#pragma once

#include "class_vmt.h"
#include "game_modules.h"
#include "server/entities.h"

namespace p2sr::sdk {

	// a funnel's beam, from its emitter or out of a portal (docs/re/server_fixes.md).
	class CProjectedTractorBeamEntity final : public CBaseEntity {
	public:
		static inline VMT< CProjectedTractorBeamEntity > vmt{ server, "CProjectedTractorBeamEntity" };
	};

}
