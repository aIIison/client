#pragma once

#include "screen_lines.h"

#include <cstddef>
#include <cstdint>

// the world overlay's flat shapes on the screen: lines, filled shapes, the label layout and the colour maths, for the
// world drawing (game thread) and the UI's label pills (presenting thread). pure maths on fixed buffers: nothing
// allocates.
namespace p2sr {
	// colour with its alpha scaled by factor (0 to 1).
	std::uint32_t scale_alpha( std::uint32_t colour, float factor ) noexcept;

	namespace overlay {
		// the overlay's theme colours (src/ui/theme/README.md), 0xAARRGGBB.
		inline constexpr std::uint32_t accent{ 0xFF5B9DFF };  // the accent, and focus
		inline constexpr std::uint32_t mint{ 0xFF7FD1B9 };    // success
		inline constexpr std::uint32_t orange{ 0xFFFF9A4D };  // behind
		inline constexpr std::uint32_t gold{ 0xFFF2C14E };    // a gold split, and the world record
		inline constexpr std::uint32_t text{ 0xFFECEDEF };

		// the pixels one dp takes on a screen this high, as on the HUD (ui_hud_dp_ratio, ui/ui_scale.h).
		constexpr float dp( float screen_height ) noexcept {
			constexpr float dp_height{ 900.0f };
			return screen_height > 0.0f ? screen_height / dp_height : 1.0f;
		}

		// how the UI moves (docs/style.md, Motion): 0.12 s, quadratic-out.
		inline constexpr float fade_seconds{ 0.12f };
		float                  ease_out( float progress ) noexcept;

		// the time a fade goes on by, given the time since the last frame: after a pause one frame's worth, so nothing
		// jumps.
		constexpr double frame_seconds( double elapsed ) noexcept {
			constexpr double longest_frame{ 0.25 };
			constexpr double usual_frame{ 1.0 / 60.0 };

			return elapsed < 0.0 || elapsed > longest_frame ? usual_frame : elapsed;
		}

		// anything weaker can't be seen: it is less than one step of an 8 bit channel's 255.
		inline constexpr float least_opacity{ 0.004f };

		// what a wall hides (docs/style.md): fills keep hidden_fill of their strength, edges hidden_edge and dashed,
		// dash_length dp drawn in every dash_period dp along the edge.
		inline constexpr float hidden_fill{ 0.35f };
		inline constexpr float hidden_edge{ 0.6f };
		inline constexpr float dash_period{ 9.0f };
		inline constexpr float dash_length{ 5.5f };

		// 0 at from, 1 at to, eased in between.
		float smooth( float from, float to, float value ) noexcept;

		// top drawn over bottom (straight alpha, 0xAARRGGBB) as one colour.
		std::uint32_t over( std::uint32_t top, std::uint32_t bottom ) noexcept;

		// where triangles go: a fixed array of capacity triangles, count written so far.
		struct triangle_sink_t {
			shape_vertex_t* m_vertices;
			std::size_t     m_count;
			std::size_t     m_capacity;

			bool room( std::size_t triangles ) const noexcept {
				return m_count <= m_capacity && m_capacity - m_count >= triangles;
			}

			void add( const shape_vertex_t& a, const shape_vertex_t& b, const shape_vertex_t& c ) noexcept {
				m_vertices[ m_count * 3 ]     = a;
				m_vertices[ m_count * 3 + 1 ] = b;
				m_vertices[ m_count * 3 + 2 ] = c;
				++m_count;
			}
		};

		// where a world edge lies in the scene: the depth buffer's value at its two ends. a line given one is a world
		// edge: its vertices carry the depth, the pixels along it and the mark that dashes what a wall hides
		// (shape_vertex_t).
		struct line_depth_t {
			float m_from;
			float m_to;
		};

		// a line, in pixels.
		struct screen_line_t {
			float               m_from_x;
			float               m_from_y;
			float               m_to_x;
			float               m_to_y;
			float               m_width;
			std::uint32_t       m_colour;
			const line_depth_t* m_depth = nullptr;  // a world edge's; null for a line on the screen only
		};

		// draws the line with a pixel of feather either side, its ends squared off by half its width so two lines at a
		// corner close it. false without room for line_triangles.
		inline constexpr std::size_t line_triangles{ 6 };
		bool                         add_line( triangle_sink_t& sink, const screen_line_t& line ) noexcept;

		// a point on a convex outline and the way it faces (outward, unit length).
		struct edge_point_t {
			float m_x;
			float m_y;
			float m_nx;
			float m_ny;
		};

		// a rounded rectangle's outline, clockwise on the screen from its top left corner; radius is cut to half the
		// shorter side.
		inline constexpr std::size_t corner_steps{ 6 };
		inline constexpr std::size_t rounded_points{ 4 * ( corner_steps + 1 ) };
		void                         rounded_outline( float left, float top, float right, float bottom, float radius,
		                                              edge_point_t ( &points )[ rounded_points ] ) noexcept;

		// a circle's outline of count points.
		void circle_outline( float x, float y, float radius, edge_point_t* points, std::size_t count ) noexcept;

		// how a filled shape looks.
		struct shape_paint_t {
			std::uint32_t m_fill;
			std::uint32_t m_border       = 0;
			float         m_border_width = 0.0f;  // pixels inward from the outline; 0 for no border
			float         m_depth        = 0.0f;  // the depth buffer's value across the whole shape
		};

		// the triangles a shape takes for an outline of points.
		constexpr std::size_t shape_triangles( std::size_t points, bool border ) noexcept {
			return points + ( border ? points * 2 : 0 ) + points * 2;
		}

		// a filled convex shape with its border, and a pixel of feather to nothing outside it. false without room for
		// its triangles.
		bool add_shape( triangle_sink_t& sink, const edge_point_t* points, std::size_t count,
		                const shape_paint_t& paint ) noexcept;

		// a label's box on the screen: m_x, m_y its top left where it wants to be. layout_labels sets m_shift (how far
		// up it moved) and m_placed. m_group: the split-screen view it is in.
		struct label_box_t {
			float        m_x;
			float        m_y;
			float        m_width;
			float        m_height;
			float        m_shift;
			bool         m_placed;
			std::uint8_t m_group = 0;
		};

		// lays boxes out in order, the first with the most say: each moves up just far enough to keep gap pixels from
		// every box of its group placed before it. one that would have to move more than max_shift isn't placed, so
		// labels never overlap.
		void layout_labels( label_box_t* boxes, std::size_t count, float gap, float max_shift ) noexcept;
	}
}
