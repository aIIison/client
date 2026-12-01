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
	// points, projected with the engine's world-to-screen matrix every frame
	// and drawn by the UI on the game's picture. Client-side only: no
	// entities, nothing on the network. Walls don't hide them: the picture's
	// depth isn't available where the UI draws. A segment passing behind
	// the camera is cut there. Shapes stay until their layer is cleared.
	// Game thread only.

	// who drew a shape: each owner adds to and clears only its own layer,
	// so the trigger overlay and the ghost never wipe each other.
	enum class draw_layer_t : std::uint8_t {
		triggers,  // the trigger view and the trigger editor
		ghost,     // the PB ghost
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
		// removes the layer's shapes; the others keep their order.
		void clear( draw_layer_t layer ) noexcept;

		std::size_t count( ) const noexcept {
			return m_count;
		}

		// once a frame: the shapes as screen lines into lines, then published.
		// with nothing drawn and nothing to clear it is one branch.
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
		};

		struct shape_t {
			shape_kind_t  m_kind;
			draw_layer_t  m_layer;
			vector_t      m_a;  // box: centre; line: from
			vector_t      m_b;  // box: size; line: to
			float         m_yaw;
			std::uint32_t m_colour;
			char          m_text[ max_text + 1 ];
		};

		std::array< shape_t, max_shapes > m_shapes{ };
		std::size_t                       m_count{ };
		bool                              m_showing{ };  // the last published frame had lines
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
}
