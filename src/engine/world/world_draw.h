#pragma once

#include "game_state.h"
#include "overlay_shapes.h"
#include "screen_lines.h"
#include "world_shapes.h"
#include "world_view.h"

#include <array>
#include <cstddef>
#include <cstdint>

// world drawing for the ghost, the trigger view and editor and the crosshair, in the menus' look (docs/style.md, World
// overlay). the shapes are projected with the engine's world-to-screen matrix every frame. labels go to the UI, which
// draws them as pills in its own font.
//
// where the 3D view ends the shapes are drawn against the scene's depth, and what a wall hides is dimmed with dashed
// edges (engine/world/scene_depth.h). without that point they are drawn whole over the game's picture.
namespace p2sr {

	// who drew a shape. each owner adds to and clears only its own layer, so the trigger overlay and the ghost never
	// wipe each other.
	enum class draw_layer_t : std::uint8_t {
		triggers,   // the trigger view and the trigger editor
		ghost,      // the ghost
		debug,      // p2sr_debug_draw
		crosshair,  // the custom crosshair and quickhud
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

	// a rect on the screen, not in the world: its top-left corner in pixels from the screen's centre, and its size.
	// the centre is the pixel at half the width and height, rounded down, as the game centres its crosshair.
	struct screen_rect_t {
		float m_x;
		float m_y;
		float m_width;
		float m_height;
	};

	// the shapes drawn over the world, for the game thread only. they stay until their layer is cleared, and nothing
	// pops: a layer fades in and out in 0.12 s, and a keyed shape fades on its own and tweens to a new colour.
	//
	// a key says which shape is the same one from one draw to the next: when a layer is cleared and drawn again, a
	// shape with the same key, kind and place among that key's shapes keeps its fade. key 0 is for shapes drawn anew
	// every frame (the ghost), which only fade with their layer.
	class WorldDraw {
	public:
		static constexpr std::size_t max_shapes{ 256 };

		// a screen rect for every split-screen slot's view.
		static constexpr std::uint8_t every_slot{ 0xFF };

		// every add returns false when the list is full, or when there is nothing to draw (no text, no size).

		// a box with soft faces in its colour, those facing the camera lighter, and edges of a constant weight. it
		// fades a little with distance. focus draws it the way the UI draws focus.
		bool add_box( draw_layer_t layer, const world_box_t& box, std::uint32_t colour, std::uint32_t key = 0,
		              bool focus = false ) noexcept;

		bool add_line( draw_layer_t layer, const vector_t& from, const vector_t& to, std::uint32_t colour,
		               std::uint32_t key = 0 ) noexcept;

		// a label standing on a world point: a pill in the UI's font with a dot of colour, over everything,
		// kept clear of the other labels, fading out with distance. up to screen_label_t::max_text bytes of
		// UTF-8; focus rings it.
		bool add_label( draw_layer_t layer, const vector_t& at, const char* text, std::uint32_t colour,
		                std::uint32_t key = 0, bool focus = false ) noexcept;

		// a handle: a disc of radius dp (the UI's units) at any distance, filled with fill and ringed with rim.
		bool add_dot( draw_layer_t layer, const vector_t& at, float radius, std::uint32_t fill, std::uint32_t rim,
		              std::uint32_t key = 0 ) noexcept;

		// a soft, solid capsule as the camera sees it: what a ball of radius sweeps from a to b, or a ball when they
		// are the same point. fill at its edge and a quarter as opaque along its middle, so it reads as a volume,
		// with a feathered rim. not drawn while either end is less than its radius in front of the camera.
		bool add_capsule( draw_layer_t layer, const vector_t& a, const vector_t& b, float radius, std::uint32_t fill,
		                  std::uint32_t rim ) noexcept;

		// a soft ribbon from one point to another, facing the camera: brightest along its middle and fading out
		// to its sides, from_width and to_width units across and coloured from_colour to to_colour along it.
		// not drawn while an end is less than half its width in front of the camera.
		bool add_ribbon( draw_layer_t layer, const vector_t& from, const vector_t& to, float from_width, float to_width,
		                 std::uint32_t from_colour, std::uint32_t to_colour ) noexcept;

		// a rect on the screen, filled with colour and never hidden by the scene. a pixel it covers in part gets that
		// part of its colour (cover_spans). rects are drawn in the order added. slot keeps it to that split-screen
		// slot's view; every_slot shows it in each.
		bool add_screen_rect( draw_layer_t layer, const screen_rect_t& rect, std::uint32_t colour,
		                      std::uint32_t key = 0, std::uint8_t slot = every_slot ) noexcept;

		// the layer's shapes go. drawn again before the next frame they are replaced (keyed ones keep their fade);
		// otherwise they fade out.
		void clear( draw_layer_t layer ) noexcept;

		// the shapes drawn and not cleared.
		std::size_t count( ) const noexcept;

		// dims the labels within width dp of one side of the screen, which an open panel lies over (the trigger
		// editor's). those a little nearer the middle dim partly, so a pill half under the panel's edge doesn't read
		// as cut. the dimming and its width tween in 0.12 s; none ends it.
		void set_label_shade( shade_side_t side, float width ) noexcept;

		// the strength a shaded label keeps.
		static constexpr float label_shade_alpha{ 0.3f };

		// once a frame, while busy( ): puts the shapes into out as screen triangles and labels, each corner with its
		// depth in the scene. now is a clock in seconds (the tests set it).
		void frame( screen_frame_t& out, const view_matrix_t& view, float width, float height ) noexcept;
		void frame( screen_frame_t& out, const view_matrix_t& view, float width, float height, double now ) noexcept;

		// split screen: the same for the index-th view of the frame, projected with that view's matrix into area, its
		// part of the back buffer. line weights and labels keep the whole screen's sizes.
		void frame_view( screen_frame_t& out, const view_matrix_t& view, const screen_view_t& area, std::uint8_t index,
		                 float screen_width, float screen_height ) noexcept;
		void frame_view( screen_frame_t& out, const view_matrix_t& view, const screen_view_t& area, std::uint8_t index,
		                 float screen_width, float screen_height, double now ) noexcept;

		// the split-screen slot (0, 1) whose view comes next: only its own screen rects and those for every slot
		// show. 0 outside split screen.
		void set_slot( std::uint8_t slot ) noexcept {
			m_slot = slot;
		}

		// whether frame( ) has work: shapes to draw or fading, or a frame still showing.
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

			// drawn as the same thing: the same key, kind, layer and slot.
			bool same_as( const shape_t& other ) const noexcept {
				if( m_layer != other.m_layer || m_slot != other.m_slot )
					return false;

				return m_key == other.m_key && m_kind == other.m_kind;
			}
		};

		// where a view goes on the back buffer, and the frame's m_view.
		struct view_place_t {
			screen_view_t m_area;
			std::uint8_t  m_tag;
			float         m_screen_width;
			float         m_screen_height;
		};

		// one view being drawn (world_draw.cpp).
		struct projection_t;

		// a new shape at the end of the list, with the fade of the cleared one it replaces. null when the list is
		// full.
		shape_t* add( shape_kind_t kind, draw_layer_t layer, std::uint32_t key, std::uint32_t colour,
		              std::uint32_t colour_b, std::uint8_t slot = every_slot ) noexcept;

		// drops the layer's cleared shapes, fading or not.
		void drop_cleared( draw_layer_t layer ) noexcept;

		// takes the cleared shape that shape replaces off the list, and its fade over.
		void replace_cleared( shape_t& shape ) noexcept;

		// how much of the fade time has passed since the last frame.
		float fade_step( double now ) noexcept;

		// moves the fades on by step (a fraction of the fade time) and drops the shapes that are gone.
		void advance( float step ) noexcept;
		void advance_label_shade( float step ) noexcept;

		// one view of the shapes into out.
		void project( screen_frame_t& out, const view_matrix_t& view, const view_place_t& place, double now ) noexcept;
		void draw( projection_t& to, const shape_t& shape ) const noexcept;

		// how much of its strength a label at x pixels keeps: 1 for all of it.
		float label_shade( float x, float width, float dp ) const noexcept;

		std::array< shape_t, max_shapes >                                      m_shapes{ };
		std::size_t                                                            m_count{ };
		std::array< float, static_cast< std::size_t >( draw_layer_t::count ) > m_layer_shown{ };
		double                                                                 m_last_frame{ -1.0 };
		shade_side_t                                                           m_shade_side{ shade_side_t::none };
		float                  m_shade_target{ };  // the width set, in dp
		std::array< float, 2 > m_shade_amount{ };  // left, right: 0 to 1, how far dimmed
		std::array< float, 2 > m_shade_width{ };   // left, right: the width now, in dp
		bool                   m_showing{ };       // the last published frame had triangles or labels
		std::uint8_t           m_slot{ };          // set_slot( )
	};
}
