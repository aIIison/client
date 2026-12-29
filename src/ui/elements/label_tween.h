#pragma once

// a label that changes without a pop: put <label-tween data-attr-text="row.button"/> in a button. When its text
// changes, the new text fades in (as .swap does: the old one leaves at once) and the width tweens from the old text's
// to the new one's, both in the theme's fast motion (0.12 s quadratic-out). Nothing runs while the text stays.
namespace p2sr {
	// makes <label-tween> known to RmlUi: once, after Rml::Initialise
	// (ui_backend.cpp).
	void register_label_tween_element( );
}
