#pragma once

#include "config.h"

// what the chosen styles make of the crosshair's and the portal indicator's settings: whether each shows at all, whether
// the client or the game draws it, and which of its settings do anything then. Settings shows only those
// (settings_layout.cpp). pure on the Config, for the tests.
namespace p2sr::crosshair {
	// the switches: off, neither the game's nor the client's shows.
	bool crosshair_shown( const Config& config ) noexcept;
	bool indicator_shown( const Config& config ) noexcept;

	// the style isn't the game's own look.
	bool own_crosshair_style( const Config& config ) noexcept;
	bool own_indicator_style( const Config& config ) noexcept;

	// shown, and drawn by the client: a shape or the player's pictures. the crosshair's colour and outline count then.
	bool crosshair_drawn( const Config& config ) noexcept;
	bool indicator_drawn( const Config& config ) noexcept;

	// drawn as a shape, whose thickness counts, and as one with arms, whose length and gap do.
	bool crosshair_has_shape( const Config& config ) noexcept;
	bool crosshair_has_arms( const Config& config ) noexcept;

	// drawn as a shape, whose colours count: a picture set has its own.
	bool indicator_has_shape( const Config& config ) noexcept;

	// the game's crosshair or a picture: its size in pixels across counts.
	bool crosshair_has_width( const Config& config ) noexcept;

	// the two share how they scale.
	bool any_shown( const Config& config ) noexcept;
	bool any_drawn( const Config& config ) noexcept;
}
