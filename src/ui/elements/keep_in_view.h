#pragma once

// two elements that keep something in sight when the on attribute appears; nothing runs otherwise.
// <keep-in-view data-attrif-on="row.selected"/> in a list row scrolls the row into view, smoothly, until all of it
// shows (the trigger editor's rule, clicked in the world); a row that already does stays where it is.
// <keep-on-screen data-attrif-on="open"/> in a popup, whose parent is its button's positioned box, shows the popup
// where it fits (popup_top) once it is laid out, unseen until then. It fades out in the same place.
namespace p2sr {
	// updates until something made or changed in this update is laid out: it
	// has its place only in the next one.
	inline constexpr int updates_to_layout{ 2 };

	// makes <keep-in-view> and <keep-on-screen> known to RmlUi: once, after
	// Rml::Initialise (ui_backend.cpp).
	void register_keep_in_view_element( );

	// where a popup's top goes, on screen: below_top (its place under the
	// button) while it fits above the view's bottom margin; else above the
	// button, whose top is anchor_top, with the same gap as below; else as low
	// as fits, never above the top margin.
	float popup_top( float anchor_top, float below_top, float gap, float height, float view_height,
	                 float margin ) noexcept;
}
