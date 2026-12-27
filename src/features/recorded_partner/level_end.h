#pragma once

#include "events.h"

// when a level is over for the partner of a full run: the game moves both robots from then on, until the next level.
namespace p2sr::recorded_partner {
	// the relay every exit runs through once both robots are in it (docs/re/coop_campaign.md, "How a level counts both
	// robots"). the event comes before the relay opens a floor or blows the robots up.
	bool ends_level( const entity_input_event_t& event ) noexcept;
}
