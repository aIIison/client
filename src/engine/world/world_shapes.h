#pragma once

#include "game_state.h"
#include "overlay_shapes.h"
#include "screen_lines.h"
#include "world_view.h"

#include <cstddef>
#include <cstdint>

// the shapes the world drawing is made of, as points and triangles: boxes, capsules and rects on whole pixels.
// pure maths on the caller's buffers; world_draw.h has the drawing itself.
namespace p2sr {

	// each channel, alpha too, from one colour toward the other by progress (0 to 1).
	std::uint32_t mix_colour( std::uint32_t from, std::uint32_t to, float progress ) noexcept;

	// a label's key when it was drawn without one: its text.
	std::uint32_t text_key( const char* text ) noexcept;

	// the depth buffer's value (0 to 1) a point depth in front of the camera is drawn at. a little nearer than it is,
	// about a unit and more far away, so a shape lying on a surface (a zone's floor) isn't hidden by it; never nearer
	// than near.
	float scene_depth( const depth_map_t& map, float depth, float near ) noexcept;

	// -- boxes in the world --

	// a box standing in the world, as a trigger zone is.
	struct world_box_t {
		vector_t m_centre;
		vector_t m_size;  // the full size on each axis, before the turn
		float    m_yaw;   // degrees about the vertical axis through the centre
	};

	// the box's twelve edges as world points: pairs of corners.
	void box_edges( const world_box_t& box, vector_t ( &edges )[ 12 ][ 2 ] ) noexcept;

	// the box's six faces as world points, each going round its face, and the way each faces (outward, unit length).
	void box_faces( const world_box_t& box, vector_t ( &faces )[ 6 ][ 4 ], vector_t ( &normals )[ 6 ] ) noexcept;

	// -- capsules on the screen --

	// a circle on the screen, in pixels, and the depth buffer's value at the front of its ball.
	struct screen_circle_t {
		float m_x;
		float m_y;
		float m_radius;
		float m_depth;
	};

	// one point of a capsule's outline: where it is, the way it faces (outward, unit length) and which circle it is on.
	struct outline_point_t {
		float m_x;
		float m_y;
		float m_nx;
		float m_ny;
		bool  m_on_b;
	};

	inline constexpr std::size_t outline_points{ 32 };

	// the most triangles one capsule takes: from its middle to the inner edge, then three rings out to the feather.
	inline constexpr std::size_t capsule_triangles{ outline_points * 2 + outline_points * 2 * 3 };

	// the outline of a capsule as the camera sees it, the convex hull of its two circles: one point per direction,
	// evenly around, each on the circle that reaches furthest that way.
	void capsule_outline( const screen_circle_t& a, const screen_circle_t& b,
	                      outline_point_t ( &points )[ outline_points ] ) noexcept;

	// a capsule's triangles into sink: fill at a quarter of its alpha along the line between the centres, fill at the
	// inner edge, a rim of a pixel or more, and a pixel's feather to nothing outside. nothing when fewer than
	// capsule_triangles are left.
	void add_capsule_triangles( overlay::triangle_sink_t& sink, const screen_circle_t& a, const screen_circle_t& b,
	                            std::uint32_t fill, std::uint32_t rim ) noexcept;

	// -- ribbons on the screen --

	// the part of a ribbon that is in front of the camera.
	struct ribbon_part_t {
		// a circle at each end, as wide as the ribbon there.
		screen_circle_t m_from;
		screen_circle_t m_to;

		// how far along the whole ribbon the ends are, 0 to 1.
		float m_first;
		float m_last;

		// the way it runs on the screen, unit length (find_way).
		float m_way_x;
		float m_way_y;
	};

	// the way from its one end to the other; false when they are on the same spot.
	bool find_way( ribbon_part_t& part ) noexcept;

	// a ribbon's four triangles into sink: its colours along the middle, clear at its sides, at least a pixel each way.
	// before and after are the ribbons it joins, or null: the sides of two meet halfway round the bend between them.
	// nothing without room for them.
	void add_ribbon_triangles( overlay::triangle_sink_t& sink, const ribbon_part_t& part, const ribbon_part_t* before,
	                           const ribbon_part_t* after, std::uint32_t start, std::uint32_t end ) noexcept;

	// -- rects on whole pixels --

	// a span of whole pixels along one axis, and how much of each a rect covers (0 to 1).
	struct cover_span_t {
		float m_from;
		float m_to;
		float m_cover;
	};

	// the spans between two sides of a rect: the pixel it covers in part on each side and the whole ones between. one
	// for a rect within one pixel or on whole pixels, 0 for an empty one.
	std::size_t cover_spans( float from, float to, cover_span_t ( &out )[ 3 ] ) noexcept;

	// where a split-screen view's own centre is, in whole pixels from the screen's. false when the view isn't on the
	// screen, as the other robot's while one is held full screen (docs/re/splitscreen.md).
	bool view_centre( const screen_view_t& area, float screen_width, float screen_height, std::int32_t& x,
	                  std::int32_t& y ) noexcept;
}
