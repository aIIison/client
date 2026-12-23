#pragma once

// the room under a Settings row for its values by place (settings/place_editor.h): put
// <place-slot data-attrif-on="..."/> under the row, and the editor (id place-editor, theme/place_editor.rml) once in
// the same scrolling list, absolutely placed. While its on attribute is there, the slot grows to the editor's height
// and keeps the editor on top of itself, so it unfolds in place, pushes the rows under it down and never covers one.
// Without it the slot folds back to nothing, the editor with it. Nothing runs while every slot is folded away.
namespace p2sr {
	// makes <place-slot> known to RmlUi: once, after Rml::Initialise
	// (ui_backend.cpp).
	void register_place_slot_element( );
}
