#include "engine_signatures.h"

namespace p2sr::game {

	namespace {

		// Portal 2 on Linux. nothing is found yet: the client module path and
		// the device signature arrive with the Linux port (#17) and the
		// renderer RE (#18), so whatever needs them stays off.
		engine_signatures_t portal2_linux( ) noexcept {
			return { };
		}

	}

	const engine_signatures_t& portal2_engine_signatures( ) noexcept {
		static const engine_signatures_t signatures{ portal2_linux( ) };
		return signatures;
	}

}
