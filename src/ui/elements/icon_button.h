#pragma once

// an icon button and its tip: <icon-button class="button small icon-button ghost" tip="Watch">â€¦</icon-button>, or
// data-attr-tip for a tip that changes. Each document has one shared .icon-tip, shown left of the button under the
// pointer (after a short wait) or of the one the keyboard is on (.is-hover, at once), and faded out when neither is.
// So a list with buttons in every row lays out no hidden tips, and nothing runs while no button changes.
namespace p2sr {
	// makes <icon-button> known to RmlUi: once, after Rml::Initialise
	// (ui_backend.cpp).
	void register_icon_button_element( );
}
