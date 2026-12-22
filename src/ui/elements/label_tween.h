#pragma once

// a label that changes without a pop (#1054): put
// <label-tween data-attr-text="row.button"/> in a button. When its text
// attribute changes, the new text fades in (as .swap does: the old one
// leaves at once) and the label's width tweens from the old text's to the
// new one's, so the button grows or shrinks smoothly. Both take the theme's
// fast motion (0.12 s quadratic-out). Nothing runs while the text stays.
namespace p2sr {
	// makes <label-tween> known to RmlUi: once, after Rml::Initialise
	// (ui_backend.cpp).
	void register_label_tween_element( );
}
