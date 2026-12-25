#pragma once

#include "events.h"

#include <cstdint>

// how a workshop map tells that it is over: by the inputs its entities and scripts send each other
// (docs/re/frontend.md, "The end of a workshop map").
namespace p2sr::workshop {
	// a map of the workshop folder, by its name as the events have it.
	bool workshop_map( const char* map ) noexcept;

	// what an input says about the map's end.
	enum class sign_t : std::uint8_t {
		none,
		fade,     // the picture starts to fade, maybe to black
		vote,     // the map is done, and asks for the player's rating
		text,     // the map is done, and says that nothing comes after it
		change,   // the map is done, and another level loads at once
		way_out,  // the level's exit is done with the player: the picture stays black
	};

	sign_t read_sign( const entity_input_event_t& event ) noexcept;
}
