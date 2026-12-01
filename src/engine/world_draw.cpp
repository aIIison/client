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

	std::uint16_t glyph_segments( char character ) noexcept {
		// digits and letters A to Z; lower case uses the upper case strokes.
		static constexpr std::uint16_t digits[ 10 ]{ 0x0C3F, 0x0006, 0x00DB, 0x008F, 0x00E6, 0x2069, 0x00FD, 0x0007, 0x00FF, 0x00EF };
		static constexpr std::uint16_t letters[ 26 ]{ 0x00F7, 0x128F, 0x0039, 0x120F, 0x00F9, 0x0071, 0x00BD, 0x00F6, 0x1209, 0x001E, 0x2470, 0x0038, 0x0536,
		                                              0x2136, 0x003F, 0x00F3, 0x203F, 0x20F3, 0x00ED, 0x1201, 0x003E, 0x0C30, 0x2836, 0x2D00, 0x1500, 0x0C09 };
		if( character >= '0' && character <= '9' )
			return digits[ character - '0' ];
		if( character >= 'a' && character <= 'z' )
			character = static_cast< char >( character - 'a' + 'A' );
		if( character >= 'A' && character <= 'Z' )
			return letters[ character - 'A' ];
		switch( character ) {
		case '-':
			return 0x00C0;
		case '+':
			return 0x12C0;
		case '/':
			return 0x0C00;
		case '_':
			return 0x0008;
		case ':':
			return 0x1200;
		case '.':
			return 0x4000;
		default:
			return 0;
		}
	}

	bool WorldDraw::add_text( draw_layer_t layer, const vector_t& at, const char* text, std::uint32_t colour ) noexcept {
		if( m_count >= max_shapes || !text )
			return false;
		shape_t& shape     = m_shapes[ m_count ];
		shape              = { shape_kind_t::text, layer, at, { }, 0.0f, colour, {} };
		std::size_t length = 0;
		for( ; text[ length ] && length < max_text; ++length )
			shape.m_text[ length ] = text[ length ];
		shape.m_text[ length ] = '\0';
		++m_count;
		return true;
	}

	bool WorldDraw::add_box( draw_layer_t layer, const vector_t& centre, const vector_t& size, float yaw, std::uint32_t colour ) noexcept {
		if( m_count >= max_shapes )
			return false;
		m_shapes[ m_count++ ] = { shape_kind_t::box, layer, centre, size, yaw, colour, {} };
		return true;
	}

	bool WorldDraw::add_line( draw_layer_t layer, const vector_t& from, const vector_t& to, std::uint32_t colour ) noexcept {
		if( m_count >= max_shapes )
			return false;
		m_shapes[ m_count++ ] = { shape_kind_t::line, layer, from, to, 0.0f, colour, {} };
		return true;
	}

	void WorldDraw::clear( draw_layer_t layer ) noexcept {
		std::size_t kept = 0;
		for( std::size_t index = 0; index < m_count; ++index ) {
			if( m_shapes[ index ].m_layer == layer )
				continue;
			if( kept != index )
				m_shapes[ kept ] = m_shapes[ index ];
			++kept;
		}
		m_count = kept;
	}

	namespace {
		// glyphs of glyph_width x glyph_height pixels, centred above the point.
		constexpr float glyph_width{ 8.0f };
		constexpr float glyph_height{ 12.0f };
		constexpr float glyph_gap{ 4.0f };
	}

	void add_label( screen_line_t* out, std::size_t& count, const char* text, float x, float y, std::uint32_t colour ) noexcept {
		std::size_t length = 0;
		while( text[ length ] )
			++length;
		float       left = x - ( static_cast< float >( length ) * ( glyph_width + glyph_gap ) - glyph_gap ) / 2.0f;
		const float top  = y - glyph_height - 4.0f;
		for( std::size_t index = 0; index < length; ++index, left += glyph_width + glyph_gap ) {
			const std::uint16_t segments = glyph_segments( text[ index ] );
			// the stroke ends on a 3 x 3 grid: 0 left/top, 1 middle, 2 right/bottom.
			static constexpr std::uint8_t strokes[ 15 ][ 4 ]{
			    { 0, 0, 2, 0 },
			    { 2, 0, 2, 1 },
			    { 2, 1, 2, 2 },
			    { 0, 2, 2, 2 },
			    { 0, 1, 0, 2 },
			    { 0, 0, 0, 1 },
			    { 0, 1, 1, 1 },
			    { 1, 1, 2, 1 },
			    { 0, 0, 1, 1 },
			    { 1, 0, 1, 1 },
			    { 2, 0, 1, 1 },
			    { 0, 2, 1, 1 },
			    { 1, 1, 1, 2 },
			    { 2, 2, 1, 1 },
			    { 2, 2, 2, 2 },
			};
			for( int segment = 0; segment < 15 && count < ScreenLines::capacity; ++segment ) {
				if( !( segments & ( 1u << segment ) ) )
					continue;
				const std::uint8_t* stroke = strokes[ segment ];
				const float         x0 = left + stroke[ 0 ] * glyph_width / 2.0f, y0 = top + stroke[ 1 ] * glyph_height / 2.0f;
				const float         y1 = top + stroke[ 3 ] * glyph_height / 2.0f;
				// the dot (segment 14) is a short stroke at the cell's bottom right.
				const float x1 = left + stroke[ 2 ] * glyph_width / 2.0f + ( segment == 14 ? 1.5f : 0.0f );
				out[ count++ ] = { x0, y0, x1, y1, colour };
			}
		}
	}

	void WorldDraw::frame( ScreenLines* lines, const view_matrix_t& view, float width, float height ) noexcept {
		if( !lines || !busy( ) )
			return;

		screen_line_t* out   = lines->write_buffer( );
		std::size_t    count = 0;
		// a segment that passes behind the camera is cut there.
		const auto add = [ & ]( const vector_t& from, const vector_t& to, std::uint32_t colour ) {
			float x0, y0, x1, y1;
			if( count < ScreenLines::capacity && segment_to_screen( view, from, to, width, height, x0, y0, x1, y1 ) )
				out[ count++ ] = { x0, y0, x1, y1, colour };
		};
		for( std::size_t index = 0; index < m_count; ++index ) {
			const shape_t& shape = m_shapes[ index ];
			if( shape.m_kind == shape_kind_t::line ) {
				add( shape.m_a, shape.m_b, shape.m_colour );
				continue;
			}
			if( shape.m_kind == shape_kind_t::text ) {
				float x = 0, y = 0;
				if( world_to_screen( view, shape.m_a, width, height, x, y ) )
					add_label( out, count, shape.m_text, x, y, shape.m_colour );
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
