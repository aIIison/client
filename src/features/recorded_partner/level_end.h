#pragma once

#include "demos/demo_values.h"
#include "events.h"

#include <cstdint>
#include <vector>

// when a level is over for the partner of a full run: the game moves both robots from then on, until the next level.
namespace p2sr::recorded_partner {
	// the relay every exit runs through once both robots are in it (docs/re/coop_campaign.md, "How a level counts both
	// robots"). the event comes before the relay opens a floor or blows the robots up.
	bool ends_level( const entity_input_event_t& event ) noexcept;

	// the last tick of a robot's track in its lift, before the map puts it into the tube for the ride out of the level;
	// -1 for a track without one. played on, the partner would be out of the exit for a player who comes later.
	std::int32_t last_in_lift( const std::vector< demos::demo_moment_t >& moments ) noexcept;
}
