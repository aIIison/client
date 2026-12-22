#pragma once

// an icon button and its tip (#1097): <icon-button class="button small
// icon-button ghost" tip="Watch">…</icon-button>, or data-attr-tip for a
// tip that changes. The label isn't in every button: each document has one
// shared .icon-tip, shown left of the button under the pointer (after a
// short wait) or of the one the keyboard is on (.is-hover, at once), and
// faded out when neither is. A list of rows with buttons in each lays out
// and restyles no hidden tips, and nothing runs while no button changes.
namespace p2sr {
	// makes <icon-button> known to RmlUi: once, after Rml::Initialise
	// (ui_backend.cpp).
	void register_icon_button_element( );
}
