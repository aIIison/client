#pragma once

// the room under a Settings row for its values by place: put <place-slot data-attrif-on="..."/> under the row, and the
// editor (id place-editor) once in the same scrolling list, absolutely placed. while on, the slot grows to the editor's
// height and keeps it on top of itself, so it unfolds in place and never covers a row.
namespace p2sr {
	// makes <place-slot> known to RmlUi: once, after Rml::Initialise
	// (ui_backend.cpp).
	void register_place_slot_element( );
}
