#include "world_draw.h"

#include <cmath>

namespace p2sr {
	void box_edges( const vector_t& centre, const vector_t& size, float yaw, vector_t ( &edges )[ 12 ][ 2 ] ) noexcept {
		const float radians = yaw * 3.14159265f / 180.0f;
		const float cosine = std::cos( radians ), sine = std::sin( radians );
		vector_t    corners[ 8 ];
		for( int index = 0; index < 8; ++index ) {
			const float x    = ( index & 1 ? 0.5f : -0.5f ) * size.m_x;
			const float y    = ( index & 2 ? 0.5f : -0.5f ) * size.m_y;
			const float z    = ( index & 4 ? 0.5f : -0.5f ) * size.m_z;
			corners[ index ] = { centre.m_x + x * cosine - y * sine, centre.m_y + x * sine + y * cosine, centre.m_z + z };
		}

		// every pair of corners that differs in exactly one axis bit.
		int edge = 0;
		for( int from = 0; from < 8; ++from ) {
			for( int bit = 1; bit < 8; bit <<= 1 ) {
				if( !( from & bit ) ) {
					edges[ edge ][ 0 ]   = corners[ from ];
					edges[ edge++ ][ 1 ] = corners[ from | bit ];
				}
			}
		}
	}

	bool WorldDraw::add_box( const vector_t& centre, const vector_t& size, float yaw, std::uint32_t colour ) noexcept {
		if( m_count >= max_shapes )
			return false;
		m_shapes[ m_count++ ] = { shape_kind_t::box, centre, size, yaw, colour };
		return true;
	}

	bool WorldDraw::add_line( const vector_t& from, const vector_t& to, std::uint32_t colour ) noexcept {
		if( m_count >= max_shapes )
			return false;
		m_shapes[ m_count++ ] = { shape_kind_t::line, from, to, 0.0f, colour };
		return true;
	}

	void WorldDraw::clear( ) noexcept {
		m_count = 0;
	}

	void WorldDraw::frame( ScreenLines* lines, const view_matrix_t& view, float width, float height ) noexcept {
		if( !lines || !busy( ) )
			return;

		screen_line_t* out   = lines->write_buffer( );
		std::size_t    count = 0;
		// a segment with an end behind the camera is left out rather than clipped.
		const auto add = [ & ]( const vector_t& from, const vector_t& to, std::uint32_t colour ) {
			float x0, y0, x1, y1;
			if( count < ScreenLines::capacity && world_to_screen( view, from, width, height, x0, y0 ) && world_to_screen( view, to, width, height, x1, y1 ) )
				out[ count++ ] = { x0, y0, x1, y1, colour };
		};
		for( std::size_t index = 0; index < m_count; ++index ) {
			const shape_t& shape = m_shapes[ index ];
			if( shape.m_kind == shape_kind_t::line ) {
				add( shape.m_a, shape.m_b, shape.m_colour );
				continue;
			}
			vector_t edges[ 12 ][ 2 ];
			box_edges( shape.m_a, shape.m_b, shape.m_yaw, edges );
			for( const auto& edge : edges )
				add( edge[ 0 ], edge[ 1 ], shape.m_colour );
		}
		lines->publish( count );
		m_showing = count != 0;
	}
}
