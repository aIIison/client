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
	// depth isn't available where the UI draws. Shapes stay until cleared.
	// Game thread only.
	class WorldDraw {
	public:
		static constexpr std::size_t max_shapes{ 128 };

		// false when the list is full.
		bool add_box( const vector_t& centre, const vector_t& size, float yaw, std::uint32_t colour ) noexcept;
		bool add_line( const vector_t& from, const vector_t& to, std::uint32_t colour ) noexcept;
		void clear( ) noexcept;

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
		};

		struct shape_t {
			shape_kind_t  m_kind;
			vector_t      m_a;  // box: centre; line: from
			vector_t      m_b;  // box: size; line: to
			float         m_yaw;
			std::uint32_t m_colour;
		};

		std::array< shape_t, max_shapes > m_shapes{ };
		std::size_t                       m_count{ };
		bool                              m_showing{ };  // the last published frame had lines
	};

	// a box's twelve edges as world points (corner pairs), rotated by yaw
	// degrees about the vertical axis through its centre.
	void box_edges( const vector_t& centre, const vector_t& size, float yaw, vector_t ( &edges )[ 12 ][ 2 ] ) noexcept;
}
