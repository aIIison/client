#pragma once

#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/Types.h>

#include <cstddef>

// the shapes an element draws by itself (graph_element.h, timeline_element.h), in pixels.
namespace p2sr {
	// how a line looks: half its width, and its soft edge outside that.
	struct line_look_t {
		Rml::ColourbPremultiplied m_colour;
		float                     m_half{ };
		float                     m_edge{ };
	};

	// the line through the points, its two edges fading out. fewer than two draw nothing.
	void add_line( Rml::Mesh& mesh, const Rml::Vector2f* points, std::size_t count, const line_look_t& look );

	// what is between the points, from left to right, and the height bottom.
	void add_area( Rml::Mesh& mesh, const Rml::Vector2f* points, std::size_t count, float bottom,
	               Rml::ColourbPremultiplied colour );

	void add_box( Rml::Mesh& mesh, Rml::Vector2f from, Rml::Vector2f to, Rml::ColourbPremultiplied colour );
}
