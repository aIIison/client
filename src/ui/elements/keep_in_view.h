#pragma once

// two elements that act when data-attrif-on appears. <keep-in-view> in a list row scrolls the row into view, smoothly.
// <keep-on-screen> in a popup shows it where it fits beside its button (popup_top), unseen until it is laid out; with
// an x attribute that isn't negative, from there on the screen (popup_left).
namespace p2sr {
	// updates until something made or changed in this update is laid out: it
	// has its place only in the next one.
	inline constexpr int updates_to_layout{ 2 };

	// makes <keep-in-view> and <keep-on-screen> known to RmlUi: once, after
	// Rml::Initialise (ui_backend.cpp).
	void register_keep_in_view_element( );

	// where a popup's top goes, on screen: below_top (its place under the button) while it fits above the view's
	// bottom margin; else above the button, whose top is anchor_top, with the same gap as below; else as low as fits,
	// never above the top margin.
	float popup_top( float anchor_top, float below_top, float gap, float height, float view_height,
	                 float margin ) noexcept;

	// where the left edge of a popup opened at x goes: there, or as far right as it fits.
	float popup_left( float x, float width, float view_width, float margin ) noexcept;
}
