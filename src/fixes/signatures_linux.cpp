#include "fixes_signatures.h"

namespace p2sr::game {

	// Portal 2 on Linux. no fix has Linux signatures yet (#100; hold_fov's
	// fov_* fields: #232), so every field stays null or 0, every fix fails
	// closed, and p2sr_status lists their rows as unavailable.
	const fixes_signatures_t& portal2_fixes_signatures( ) noexcept {
		static const fixes_signatures_t signatures{ };
		return signatures;
	}

}
