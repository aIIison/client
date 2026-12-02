#pragma once

#include <cstddef>

// a line graph any document can show (the HUD's performance overlay, #502):
// <graph data-attr-values="name"/>, sized by its RCSS like any block, the
// line in its colour with a soft fill under it fading to nothing at the
// bottom and a faint guide across its middle. The values attribute holds
// one character per point, oldest (left) first, spread across the width:
// graph_point( ) of a fraction of the height, or graph_no_point where there
// is nothing (yet). The element builds its geometry again only when the
// values, its size, colour or opacity change, so a still graph costs
// nothing per frame. This header stays free of RmlUi, so a feature can fill
// a graph's values without it.
namespace p2sr {
	// a point with no value: the line breaks there.
	inline constexpr char graph_no_point{ ' ' };

	// the heights a point can take, bottom to top, written '!' to '~'.
	inline constexpr char        graph_lowest{ '!' };
	inline constexpr std::size_t graph_levels{ 94 };

	// a point at fraction of the graph's height (0 the bottom, 1 the top),
	// clamped to it; a value that isn't a number reads as the bottom.
	inline char graph_point( float fraction ) noexcept {
		if( !( fraction > 0.0f ) )
			return graph_lowest;
		const float top   = static_cast< float >( graph_levels - 1 );
		const float level = fraction >= 1.0f ? top : fraction * top + 0.5f;
		return static_cast< char >( graph_lowest + static_cast< int >( level ) );
	}

	// a point's height as a fraction; negative for graph_no_point or any
	// other character that isn't a point.
	inline float graph_fraction( char point ) noexcept {
		if( point < graph_lowest || point >= static_cast< char >( graph_lowest + graph_levels ) )
			return -1.0f;
		return static_cast< float >( point - graph_lowest ) / static_cast< float >( graph_levels - 1 );
	}

	// makes <graph> known to RmlUi: once, after Rml::Initialise (ui_backend.cpp).
	void register_graph_element( );
}
