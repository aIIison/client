#pragma once

// a row that folds away and unfolds: <fold-row data-attr-row="row.id" data-attrif-folded="row.folded"> around it. its
// height tweens, cutting off what is in it, and once unfolded it scrolls into view. a list reuses its elements, so a
// change of row and folded together is another row in its place, there (or away) at once.
namespace p2sr {
	// makes <fold-row> known to RmlUi: once, after Rml::Initialise (ui_backend.cpp).
	void register_fold_row_element( );
}
