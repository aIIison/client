#pragma once

namespace Rml {
	class ElementDocument;
}

// a number's slider: <number-slider place> around a track, a fill and a knob (theme/number_field.rml).
// a press or a drag sends slide with the place under the mouse (ev.place). the knob goes where the model then puts the
// value: at once while dragged, else it glides.
namespace p2sr {
	// makes <number-slider> known to RmlUi: once, after Rml::Initialise (ui_backend.cpp).
	void register_number_slider_element( );

	// the wheel over a number-row with the class taken, the row the player pressed last, sends its slider the step event
	// of the number's field; over any other it scrolls the page. once per loaded document.
	void watch_slider_wheel( Rml::ElementDocument* document );
}
