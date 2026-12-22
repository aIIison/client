#pragma once

// a list row that scrolls into view when it is chosen from elsewhere (the
// trigger editor's rule, clicked in the world): put
// <keep-in-view data-attrif-on="row.selected"/> in the row. When its on
// attribute appears, the row around it scrolls smoothly until all of it
// shows; a row that already does stays where it is. Nothing runs otherwise.
//
// a popup that opens under its button and has to stay on screen (a row's
// menu, a dropdown list): put <keep-on-screen data-attrif-on="open"/>
// in the popup, whose parent is the button's positioned box. When its on
// attribute appears, the popup stays unseen until it is laid out, then
// shows, fading in, above the button if it doesn't fit under it, or as far
// up as keeps all of it on screen. It stays there while it fades out. Nothing
// runs otherwise.
namespace p2sr {
	// makes <keep-in-view> and <keep-on-screen> known to RmlUi: once, after
	// Rml::Initialise (ui_backend.cpp).
	void register_keep_in_view_element( );

	// where a popup's top goes, on screen: below_top (its place under the
	// button) while it fits above the view's bottom margin; else above the
	// button, as far from it as below; else as low as fits, never above the
	// top margin. anchor_top is the button's top.
	float popup_top( float anchor_top, float below_top, float gap, float height, float view_height,
	                 float margin ) noexcept;
}
