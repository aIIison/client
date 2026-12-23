#pragma once

// an icon button and its tip: <icon-button class="button small icon-button ghost" tip="Watch">…</icon-button>, or
// data-attr-tip for one that changes. each document has one shared .icon-tip, shown left of the button under the
// pointer or the one the keyboard is on, so a long list lays out no hidden tips.
namespace p2sr {
	// makes <icon-button> known to RmlUi: once, after Rml::Initialise
	// (ui_backend.cpp).
	void register_icon_button_element( );
}
