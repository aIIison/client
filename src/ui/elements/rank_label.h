#pragma once

// a board place in its colour: <rank-label data-attr-rank="entry.rank"/> shows the text of display::format_rank ("#12")
// in the colour the boards' website gives that place (rank_colour.h), and a trophy instead of "#1". Any other text (the
// dash of no place) keeps the colour around it. With trophy="none" first place stays "#1": the places by points.
namespace p2sr {
	// makes <rank-label> known to RmlUi: once, after Rml::Initialise (ui_backend.cpp).
	void register_rank_label_element( );
}
