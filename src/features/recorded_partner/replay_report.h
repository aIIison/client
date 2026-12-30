#pragma once

#include "replay.h"

namespace p2sr {
	class Report;
}

// what the runs that play the robots do besides their inputs, for the demos.
namespace p2sr::recorded_partner {
	// null for a robot that no run plays.
	void report_replays( Report& report, const Replay* blue, const Replay* orange );
}
