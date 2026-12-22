#pragma once

#include "game_state.h"
#include "overlay_shapes.h"
#include "screen_lines.h"
#include "world_view.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace p2sr {
	// world drawing for the ghost, the trigger view and the trigger editor
	// (#91, #371, #388), in the menus' look (docs/style.md, World overlay):
	// zone boxes with soft faces and crisp edges, lines, handles, soft
	// capsules and ribbons, projected with the engine's world-to-screen
	// matrix every frame, and labels the UI draws as pills in its own font.
	// Line weights and handles keep their size in pixels at any distance.
	// Where the 3D view ends the shapes are drawn against the scene's depth,
	// and what a wall hides is dimmed with dashed edges (#408,
	// engine/world/scene_depth.h); without that point they are drawn whole over
	// the game's picture. A shape passing nearer than the camera's near
	// plane is cut there.
	// Shapes stay until their layer is cleared, and nothing pops: a layer
	// fades in and out in 0.12 s, a keyed shape (see below) fades on its own
	// and tweens to a new colour. Game thread only.

	// who drew a shape: each owner adds to and clears only its own layer,
	// so the trigger overlay and the ghost never wipe each other.
	enum class draw_layer_t : std::uint8_t {
		triggers,   // the trigger view and the trigger editor
		ghost,      // the ghost
		debug,      // p2sr_debug_draw
		crosshair,  // the custom crosshair and quickhud (#774)
		count
	};

	// the overlay's theme colours (src/ui/theme/README.md), 0xAARRGGBB.
	namespace overlay {
		inline constexpr std::uint32_t accent{ 0xFF5B9DFF };  // the accent, and focus
		inline constexpr std::uint32_t mint{ 0xFF7FD1B9 };    // success
		inline constexpr std::uint32_t orange{ 0xFFFF9A4D };  // behind
		inline constexpr std::uint32_t text{ 0xFFECEDEF };
	}

	// a side of the screen a panel lies over (set_label_shade).
	enum class shade_side_t : std::uint8_t {
		none,
		left,
		right,
	};

	// key: the same shape from one draw to the next. A layer that is
	// cleared and drawn again (a trigger set after an edit) keeps the fade of
	// a shape drawn with the same key, kind and place among that key's
	// shapes, and tweens it to its new colour; a new key fades in, and one
	// not drawn again fades out. 0 for shapes drawn anew every frame (the
	// ghost): they only fade with their layer.
	class WorldDraw {
	public:
		static constexpr std::size_t max_shapes{ 256 };
		// a screen rect for every split-screen slot's view (#1399).
		static constexpr std::uint8_t every_slot{ 0xFF };

		// a box (centre, size, yaw, as a trigger zone): faces filled softly
		// in its colour, those facing the camera lighter, and edges of a
		// constant weight; focus draws it the way the UI draws focus. Fades
		// a little with distance. false when the list is full.
		bool add_box( draw_layer_t layer, const vector_t& centre, const vector_t& size, float yaw, std::uint32_t colour, std::uint32_t key = 0, bool focus = false ) noexcept;
		bool add_line( draw_layer_t layer, const vector_t& from, const vector_t& to, std::uint32_t colour, std::uint32_t key = 0 ) noexcept;
		// a label standing on a world point: a pill in the UI's font with a
		// dot of colour, over everything, kept clear of the other labels,
		// fading out with distance. up to screen_label_t::max_text bytes of
		// UTF-8; focus rings it.
		bool add_label( draw_layer_t layer, const vector_t& at, const char* text, std::uint32_t colour, std::uint32_t key = 0, bool focus = false ) noexcept;
		// a handle: a disc of radius dp (the UI's units) at any distance,
		// filled with fill and ringed with rim.
		bool add_dot( draw_layer_t layer, const vector_t& at, float radius, std::uint32_t fill, std::uint32_t rim, std::uint32_t key = 0 ) noexcept;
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
		// a rect on the screen, not in the world (#774): x and y its top-left
		// corner in pixels from the screen's centre (the pixel at half the
		// width and height, rounded down, as the game centres its
		// crosshair), width and height in pixels, filled with colour and
		// never hidden by the scene; a fraction of a pixel drawn as the part
		// of the pixel it covers (#1415, cover_spans). drawn in the order
		// added. slot keeps it to that split-screen slot's view (#1399);
		// every_slot shows it in each.
		bool add_screen_rect( draw_layer_t layer, float x, float y, float width, float height, std::uint32_t colour, std::uint32_t key = 0,
		                      std::uint8_t slot = every_slot ) noexcept;
		// the layer's shapes go: drawn again before the next frame, they are
		// replaced (keyed ones keep their fade); otherwise they fade out.
		void clear( draw_layer_t layer ) noexcept;

		// the shapes drawn and not cleared.
		std::size_t count( ) const noexcept;

		// labels within width dp of one side of the screen show at
		// label_shade_alpha of their strength, and those a little nearer the
		// middle partly so: an open panel lies over that side (the trigger
		// editor's, #874), and a pill half under its edge shouldn't read as
		// cut. the dimming and its width tween in 0.12 s; none ends it.
		void set_label_shade( shade_side_t side, float width ) noexcept;

		// the strength a shaded label keeps.
		static constexpr float label_shade_alpha{ 0.3f };

		// once a frame, while busy( ): the shapes as screen triangles and
		// labels into out, each corner with its depth in the scene. now is a
		// clock in seconds (the tests set it).
		void frame( screen_frame_t& out, const view_matrix_t& view, float width, float height ) noexcept;
		void frame( screen_frame_t& out, const view_matrix_t& view, float width, float height, double now ) noexcept;

		// split screen (#1081): the frame of one view, the index-th of the
		// frame, projected with that view's matrix into area, its part of a
		// back buffer screen_width x screen_height pixels, and kept to it.
		// Weights and labels keep the whole screen's sizes.
		void frame_view( screen_frame_t& out, const view_matrix_t& view, const screen_view_t& area, std::uint8_t index, float screen_width, float screen_height ) noexcept;
		void frame_view( screen_frame_t& out, const view_matrix_t& view, const screen_view_t& area, std::uint8_t index, float screen_width, float screen_height,
		                 double now ) noexcept;

		// the split-screen slot (0, 1) whose view the next frame( ) or
		// frame_view( ) projects: only its own screen rects and those for
		// every slot show (#1399). 0 outside split screen.
		void set_slot( std::uint8_t slot ) noexcept {
			m_slot = slot;
		}

		// whether frame( ) has work: shapes to draw or fading, or a frame
		// still showing.
		bool busy( ) const noexcept {
			return m_count != 0 || m_showing;
		}

	private:
		enum class shape_kind_t : std::uint8_t {
			box,
			line,
			label,
			dot,
			capsule,
			ribbon,
			screen_rect,
		};

		struct shape_t {
			shape_kind_t  m_kind;
			draw_layer_t  m_layer;
			bool          m_focus;
			bool          m_cleared;  // cleared and not drawn again: leaving
			vector_t      m_a;        // box: centre; line, capsule, ribbon: from; label, dot: where; screen rect: x, y
			vector_t      m_b;        // box: size; line, capsule, ribbon: to; screen rect: width, height
			float         m_yaw;
			std::uint32_t m_colour;    // capsule, dot: the fill; ribbon: at from
			std::uint32_t m_colour_b;  // capsule, dot: the rim; ribbon: at to
			float         m_size_a;    // capsule: the radius; ribbon: the width at from; dot: the radius
			float         m_size_b;    // ribbon: the width at to
			std::uint32_t m_key;
			std::uint8_t  m_slot;   // screen rect: the slot whose view shows it, or every_slot
			float         m_shown;  // 0 to 1: how far it has faded in
			float         m_tween;  // 0 to 1: how far from the from colours to its own
			std::uint32_t m_from;
			std::uint32_t m_from_b;
			char          m_text[ screen_label_t::max_text + 1 ];
		};

		// a new shape at the end of the list in these colours, matched with
		// the cleared shape it replaces (of the same slot); null when the list
		// is full.
		shape_t* add( shape_kind_t kind, draw_layer_t layer, std::uint32_t key, std::uint32_t colour, std::uint32_t colour_b, std::uint8_t slot = every_slot ) noexcept;
		// moves the fades on by step (a fraction of the fade time) and
		// drops the shapes that are gone.
		void advance( float step ) noexcept;
		// frame( ) and frame_view( ): tag is the frame's m_view.
		void project( screen_frame_t& out, const view_matrix_t& view, const screen_view_t& area, std::uint8_t tag, float screen_width, float screen_height, double now ) noexcept;
		// how much a label at x pixels is dimmed: 1 for not at all.
		float label_shade( float x, float width, float dp ) const noexcept;

		std::array< shape_t, max_shapes >                                      m_shapes{ };
		std::size_t                                                            m_count{ };
		std::array< float, static_cast< std::size_t >( draw_layer_t::count ) > m_layer_shown{ };
		double                                                                 m_last_frame{ -1.0 };
		shade_side_t                                                           m_shade_side{ shade_side_t::none };
		float                                                                  m_shade_target{ };  // the width set, in dp
		std::array< float, 2 >                                                 m_shade_amount{ };  // left, right: 0 to 1, how far dimmed
		std::array< float, 2 >                                                 m_shade_width{ };   // left, right: the width now, in dp
		bool                                                                   m_showing{ };       // the last published frame had triangles or labels
		std::uint8_t                                                           m_slot{ };          // set_slot( )
	};

	// a box's twelve edges as world points (corner pairs), rotated by yaw
	// degrees about the vertical axis through its centre.
	void box_edges( const vector_t& centre, const vector_t& size, float yaw, vector_t ( &edges )[ 12 ][ 2 ] ) noexcept;

	// a box's six faces as world points, each going round its face, and the
	// way each faces (outward, unit length).
	void box_faces( const vector_t& centre, const vector_t& size, float yaw, vector_t ( &faces )[ 6 ][ 4 ], vector_t ( &normals )[ 6 ] ) noexcept;

	// ---- capsules on the screen -------------------------------------------------

	// a circle on the screen: centre and radius in pixels, and the depth
	// buffer's value at the front of its ball.
	struct screen_circle_t {
		float m_x;
		float m_y;
		float m_radius;
		float m_depth;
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

	// a capsule's triangles into sink: fill at a quarter of its alpha along
	// the line between the centres, fill at the inner edge, a rim of a pixel
	// or more, and a pixel's feather to nothing outside. nothing when fewer
	// than capsule_triangles are left.
	void add_capsule_triangles( overlay::triangle_sink_t& sink, const screen_circle_t& a, const screen_circle_t& b, std::uint32_t fill, std::uint32_t rim ) noexcept;

	// the depth buffer's value (0 to 1) a point depth in front of the
	// camera is drawn at: a little nearer than it is, about a unit and more
	// far away, so a shape lying on a surface (a zone's floor) isn't hidden
	// by it. never nearer than near.
	float scene_depth( const depth_map_t& map, float depth, float near ) noexcept;

	// a label's key when it was drawn without one: its text.
	std::uint32_t text_key( const char* text ) noexcept;

	// the pixels from one side of a screen rect to the other along one axis
	// (#1415): a span of whole pixels and how much of each the rect covers,
	// 0 to 1. at most three: the pixel it covers in part on each side and
	// the whole ones between; one for a rect within one pixel, or on whole
	// pixels. 0 for none.
	struct cover_span_t {
		float m_from;
		float m_to;
		float m_cover;
	};
	std::size_t cover_spans( float from, float to, cover_span_t ( &out )[ 3 ] ) noexcept;

	// a split-screen view's centre, where screen rects are centred in it,
	// in whole pixels from the screen's centre (#1412): x and y. false when
	// the view isn't on a screen_width x screen_height screen, as the other
	// robot's while one is held full screen (docs/re/splitscreen.md).
	bool view_centre( const screen_view_t& area, float screen_width, float screen_height, std::int32_t& x, std::int32_t& y ) noexcept;
}
