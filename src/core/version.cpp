#include "version.h"

#include "p2sr_version.h"

namespace p2sr {
	const char* version( ) noexcept {
		return P2SR_VERSION;
	}

	const char* user_agent( ) noexcept {
		return "P2SR-Client/" P2SR_VERSION;
	}
}
