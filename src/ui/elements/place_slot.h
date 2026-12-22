#pragma once

// the room under a Settings row for its values by place (#1269,
// settings/place_editor.h): put <place-slot data-attrif-on="..."/> under the
// row, and the editor (id place-editor, theme/place_editor.rml) once in the
// same scrolling list, absolutely placed. While its on attribute is there,
// the slot grows to the editor's height in a short tween, pushing the rows
// under it down, and keeps the editor on top of itself, as wide as the row
// and clipped to the slot's height, so it unfolds in place and never covers
// another row; it follows the editor as it grows or shrinks. Without it the
// slot folds back to nothing (the editor, closing, folds with it). As it
// grows, the list scrolls until all of the editor shows. A slot in
// a hidden copy of the row leaves the editor alone. Nothing runs while every
// slot is folded away.
namespace p2sr {
	// makes <place-slot> known to RmlUi: once, after Rml::Initialise
	// (ui_backend.cpp).
	void register_place_slot_element( );
}
