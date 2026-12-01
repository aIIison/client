#pragma once

#include "game_state.h"
#include "screen_lines.h"
#include "world_view.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace p2sr {
	// world drawing for the ghost, the trigger view and the trigger editor
	// (#91): boxes (centre, size, yaw, as a trigger zone) and lines at world
	// points, and soft filled capsules and ribbons (#371), projected with the
	// engine's world-to-screen matrix every frame and drawn by the UI on the
	// game's picture. Client-side only: no entities, nothing on the network.
	// Walls don't hide them: the picture's depth isn't available where the UI
	// draws. A segment passing behind the camera is cut there. Shapes stay
	// until their layer is cleared. Game thread only.

	// who drew a shape: each owner adds to and clears only its own layer,
	// so the trigger overlay and the ghost never wipe each other.
	enum class draw_layer_t : std::uint8_t {
		triggers,  // the trigger view and the trigger editor
		ghost,     // the ghost
		debug,     // p2sr_debug_draw
	};

	class WorldDraw {
	public:
		static constexpr std::size_t max_shapes{ 128 };

		// false when the list is full.
		bool add_box( draw_layer_t layer, const vector_t& centre, const vector_t& size, float yaw, std::uint32_t colour ) noexcept;
		bool add_line( draw_layer_t layer, const vector_t& from, const vector_t& to, std::uint32_t colour ) noexcept;
		// a short label centred above a world point, drawn in line strokes:
		// letters (shown upper case), digits, space and - . : / + _ ; other
		// characters are left blank. up to max_text characters.
		bool                         add_text( draw_layer_t layer, const vector_t& at, const char* text, std::uint32_t colour ) noexcept;
		static constexpr std::size_t max_text{ 31 };
		// a soft, solid capsule: what a ball of radius sweeps from a to b (a
		// ball when they are the same point) as the camera sees it. fill
		// toward its edge and a quarter as opaque along its middle, so it
		// reads as a volume; a rim of rim colour, feathered outside. not drawn
		// while either end is less than its radius in front of the camera.
		bool add_capsule( draw_layer_t layer, const vector_t& a, const vector_t& b, float radius, std::uint32_t fill, std::uint32_t rim ) noexcept;
		// a soft ribbon from one point to another, facing the camera:
		// brightest along its middle and fading out to its sides, from_width
		// and to_width units across and coloured from_colour to to_colour
		// along it. not drawn while an end is less than half its width in
		// front of the camera.
		bool add_ribbon( draw_layer_t layer, const vector_t& from, const vector_t& to, float from_width, float to_width, std::uint32_t from_colour,
		                 std::uint32_t to_colour ) noexcept;
		// removes the layer's shapes; the others keep their order.
		void clear( draw_layer_t layer ) noexcept;

		std::size_t count( ) const noexcept {
			return m_count;
		}

		// once a frame: the shapes as screen lines and triangles into lines,
		// then published. with nothing drawn and nothing to clear it is one
		// branch.
		void frame( ScreenLines* lines, const view_matrix_t& view, float width, float height ) noexcept;

		// whether frame( ) has work: shapes to draw, or lines still showing.
		bool busy( ) const noexcept {
			return m_count != 0 || m_showing;
		}

	private:
		enum class shape_kind_t : std::uint8_t {
			box,
			line,
			text,
			capsule,
			ribbon,
		};

		struct shape_t {
			shape_kind_t  m_kind;
			draw_layer_t  m_layer;
			vector_t      m_a;  // box: centre; line, capsule, ribbon: from
			vector_t      m_b;  // box: size; line, capsule, ribbon: to
			float         m_yaw;
			std::uint32_t m_colour;  // capsule: the fill; ribbon: at from
			char          m_text[ max_text + 1 ];
			float         m_size_a;    // capsule: the radius; ribbon: the width at from
			float         m_size_b;    // ribbon: the width at to
			std::uint32_t m_colour_b;  // capsule: the rim; ribbon: at to
		};

		std::array< shape_t, max_shapes > m_shapes{ };
		std::size_t                       m_count{ };
		bool                              m_showing{ };  // the last published frame had lines or triangles
	};

	// a box's twelve edges as world points (corner pairs), rotated by yaw
	// degrees about the vertical axis through its centre.
	void box_edges( const vector_t& centre, const vector_t& size, float yaw, vector_t ( &edges )[ 12 ][ 2 ] ) noexcept;

	// the 14-segment strokes of a character (bit n is segment n, in the
	// common alphanumeric display order: a b c d e f g1 g2 h j k l m n, then
	// the dot); 0 for a blank or unknown character.
	std::uint16_t glyph_segments( char character ) noexcept;

	// a label's strokes into out from count on (stopping at the buffer's
	// capacity), centred above the screen point x, y.
	void add_label( screen_line_t* out, std::size_t& count, const char* text, float x, float y, std::uint32_t colour ) noexcept;

	// ---- capsules on the screen -------------------------------------------------

	// a circle on the screen: centre and radius in pixels.
	struct screen_circle_t {
		float m_x;
		float m_y;
		float m_radius;
	};

	// one point of a capsule's outline: where it is, the way it faces
	// (outward, unit length) and which circle it lies on.
	struct outline_point_t {
		float m_x;
		float m_y;
		float m_nx;
		float m_ny;
		bool  m_on_b;
	};

	inline constexpr std::size_t outline_points{ 32 };

	// the most triangles one capsule takes: from its middle to the inner
	// edge, then three rings out to the feather.
	inline constexpr std::size_t capsule_triangles{ outline_points * 2 + outline_points * 2 * 3 };

	// the outline of the two circles' convex hull (a capsule as the camera
	// sees it): one point per direction, evenly around, each on the circle
	// that reaches furthest that way.
	void capsule_outline( const screen_circle_t& a, const screen_circle_t& b, outline_point_t ( &points )[ outline_points ] ) noexcept;

	// a capsule's triangles into out from count on: fill at a quarter of its
	// alpha along the line between the centres, fill at the inner edge, a
	// rim of a pixel or more, and a pixel's feather to nothing outside.
	// nothing when fewer than capsule_triangles are left of capacity.
	void add_capsule_triangles( shape_vertex_t* out, std::size_t& count, std::size_t capacity, const screen_circle_t& a, const screen_circle_t& b, std::uint32_t fill,
	                            std::uint32_t rim ) noexcept;

	// colour with its alpha scaled by factor (0 to 1).
	std::uint32_t scale_alpha( std::uint32_t colour, float factor ) noexcept;
}
