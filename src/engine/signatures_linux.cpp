#include "engine_signatures.h"

namespace p2sr::game {

	namespace {

		// Portal 2 on Linux. nothing is filled in yet: the module names, the
		// ConColorMsg export, the client module path and the device signature
		// need the Linux binaries (#36, #8), so every module lookup finds
		// nothing and whatever needs one stays off. the engine bridge's
		// signatures, slots and entity offsets (docs/re/engine_events.md) are
		// unverified on Linux and stay null until #36, so p2sr_status lists
		// every bridge piece as unavailable there.
		engine_signatures_t portal2_linux( ) noexcept {
			return { };
		}

	}

	const engine_signatures_t& portal2_engine_signatures( ) noexcept {
		static const engine_signatures_t signatures{ portal2_linux( ) };
		return signatures;
	}

}
