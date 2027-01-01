#pragma once

#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/Types.h>

#include <cstddef>

// the shapes an element draws by itself (graph_element.h, timeline_element.h), in pixels. their edges fade, so that they
// have no steps where they slant, as everything on a tilted panel does.
namespace p2sr {
	// how wide the fade is, whatever the UI's scale: half of it inside the shape's edge, half outside.
	inline constexpr float soft_edge{ 1.25f };

	struct line_look_t {
		Rml::ColourbPremultiplied m_colour;
		float                     m_width{ };
	};

	// the line through the points. fewer than two draw nothing.
	void add_line( Rml::Mesh& mesh, const Rml::Vector2f* points, std::size_t count, const line_look_t& look );

	// what is between the points, from left to right, and the height bottom. a line over the points hides its upper edge,
	// the only hard one beside its two ends.
	void add_area( Rml::Mesh& mesh, const Rml::Vector2f* points, std::size_t count, float bottom,
	               Rml::ColourbPremultiplied colour );

	void add_box( Rml::Mesh& mesh, Rml::Vector2f from, Rml::Vector2f to, Rml::ColourbPremultiplied colour );
}
