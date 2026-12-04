#pragma once

// a list row that scrolls into view when it is chosen from elsewhere (the
// trigger editor's rule, clicked in the world, #660): put
// <keep-in-view data-attrif-on="row.selected"/> in the row. When its on
// attribute appears, the row around it scrolls smoothly until all of it
// shows; a row that already does stays where it is. Nothing runs otherwise.
namespace p2sr {
	// makes <keep-in-view> known to RmlUi: once, after Rml::Initialise (ui_backend.cpp).
	void register_keep_in_view_element( );
}
