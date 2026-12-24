#pragma once

#include "game_modules.h"
#include "signature.h"

namespace p2sr::sdk {

	// which leaves of the level the client's models are in.
	class CClientLeafSystem {
	public:
		// BuildRenderablesList, where it calls ExtractOccludedRenderables, which takes the models that the level's
		// occluders hide out of a view's list and returns how many are left (docs/re/fixes.md). 1 is the call.
		static constexpr Signature extract_occluded_call{ client, "FC 52 56 50 8B CF [1: E8 ? ? ? ?]",
		                                                  "57 56 50 53 [1: E8 ? ? ? ?] 83 C4 0C FF B5" };
	};

}
