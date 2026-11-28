#include "engine_signatures.h"

namespace p2sr::game {

	namespace {

		// Portal 2 on Linux. nothing is filled in yet: the module names, the
		// ConColorMsg export, the client module path and the device signature
		// need the Linux binaries (#36, #8), so every module lookup finds
		// nothing and whatever needs one stays off.
		engine_signatures_t portal2_linux( ) noexcept {
			return { };
		}

	}

	const engine_signatures_t& portal2_engine_signatures( ) noexcept {
		static const engine_signatures_t signatures{ portal2_linux( ) };
		return signatures;
	}

}
