#pragma once

// <timeline curve marks place watched-from watched-to/>: a run's speed (a graph's points), what happens in it, and a
// handle at place. all but the curve are places from 0, the start, to 1, the end. a press or a drag sends slide with
// the one under the mouse (ev.place), on a tilted panel too; the handle goes where the model then puts it.
namespace p2sr {
	// makes <timeline> known to RmlUi: once, after Rml::Initialise (ui_backend.cpp).
	void register_timeline_element( );
}
