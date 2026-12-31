#pragma once

// a number's slider: <number-slider place> around a track, a fill and a knob (theme/number_field.rml).
// a press or a drag sends slide with the place under the mouse (ev.place), the wheel sends step, as the number's field
// does. the knob goes where the model then puts the value: at once while dragged, else it glides.
namespace p2sr {
	// makes <number-slider> known to RmlUi: once, after Rml::Initialise (ui_backend.cpp).
	void register_number_slider_element( );
}
