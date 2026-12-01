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
		shape              = { shape_kind_t::text, layer, at, { }, 0.0f, colour, { }, 0.0f, 0.0f, 0 };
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
		m_shapes[ m_count++ ] = { shape_kind_t::box, layer, centre, size, yaw, colour, { }, 0.0f, 0.0f, 0 };
		return true;
	}

	bool WorldDraw::add_line( draw_layer_t layer, const vector_t& from, const vector_t& to, std::uint32_t colour ) noexcept {
		if( m_count >= max_shapes )
			return false;
		m_shapes[ m_count++ ] = { shape_kind_t::line, layer, from, to, 0.0f, colour, { }, 0.0f, 0.0f, 0 };
		return true;
	}

	bool WorldDraw::add_capsule( draw_layer_t layer, const vector_t& a, const vector_t& b, float radius, std::uint32_t fill, std::uint32_t rim ) noexcept {
		if( m_count >= max_shapes || !( radius > 0.0f ) )
			return false;
		m_shapes[ m_count++ ] = { shape_kind_t::capsule, layer, a, b, 0.0f, fill, { }, radius, radius, rim };
		return true;
	}

	bool WorldDraw::add_ribbon( draw_layer_t layer, const vector_t& from, const vector_t& to, float from_width, float to_width, std::uint32_t from_colour,
	                            std::uint32_t to_colour ) noexcept {
		if( m_count >= max_shapes )
			return false;
		m_shapes[ m_count++ ] = { shape_kind_t::ribbon, layer, from, to, 0.0f, from_colour, { }, from_width, to_width, to_colour };
		return true;
	}

	std::uint32_t scale_alpha( std::uint32_t colour, float factor ) noexcept {
		factor                    = factor < 0.0f ? 0.0f : ( factor > 1.0f ? 1.0f : factor );
		const std::uint32_t alpha = static_cast< std::uint32_t >( static_cast< float >( colour >> 24 ) * factor + 0.5f );
		return ( alpha << 24 ) | ( colour & 0x00FFFFFFu );
	}

	void capsule_outline( const screen_circle_t& a, const screen_circle_t& b, outline_point_t ( &points )[ outline_points ] ) noexcept {
		// the hull's furthest point in a direction is on the circle whose
		// centre and radius reach furthest that way; between the two arcs
		// the neighbouring points join along the tangent.
		constexpr float step = 2.0f * 3.14159265f / static_cast< float >( outline_points );
		for( std::size_t index = 0; index < outline_points; ++index ) {
			const float            angle = step * static_cast< float >( index );
			const float            nx = std::cos( angle ), ny = std::sin( angle );
			const bool             on_b   = b.m_x * nx + b.m_y * ny + b.m_radius > a.m_x * nx + a.m_y * ny + a.m_radius;
			const screen_circle_t& circle = on_b ? b : a;
			points[ index ]               = { circle.m_x + circle.m_radius * nx, circle.m_y + circle.m_radius * ny, nx, ny, on_b };
		}
	}

	void add_capsule_triangles( shape_vertex_t* out, std::size_t& count, std::size_t capacity, const screen_circle_t& a, const screen_circle_t& b, std::uint32_t fill,
	                            std::uint32_t rim ) noexcept {
		if( count > capacity || capacity - count < capsule_triangles )
			return;

		outline_point_t outline[ outline_points ];
		capsule_outline( a, b, outline );

		// the rings, as offsets from the outline in pixels (inward negative):
		// the fill's inner edge, the rim's inner and outer edge, the feather.
		// a small capsule keeps its rings inside its smaller circle.
		const float smaller           = a.m_radius < b.m_radius ? a.m_radius : b.m_radius;
		float       rim_width         = smaller * 0.12f;
		rim_width                     = rim_width < 1.0f ? 1.0f : ( rim_width > 3.0f ? 3.0f : rim_width );
		const float         inner     = rim_width + 1.5f < smaller * 0.8f ? rim_width + 1.5f : smaller * 0.8f;
		const float         rim_inner = rim_width < inner ? rim_width : inner;
		const float         offsets[ 4 ]{ -inner, -rim_inner, 0.0f, 1.0f };
		const std::uint32_t colours[ 4 ]{ fill, rim, rim, rim & 0x00FFFFFFu };
		const std::uint32_t middle = scale_alpha( fill, 0.25f );

		const auto ring = [ & ]( std::size_t point, std::size_t level ) -> shape_vertex_t {
			const outline_point_t& at = outline[ point % outline_points ];
			return { at.m_x + at.m_nx * offsets[ level ], at.m_y + at.m_ny * offsets[ level ], colours[ level ] };
		};
		const auto centre = [ & ]( std::size_t point ) -> shape_vertex_t {
			const screen_circle_t& circle = outline[ point % outline_points ].m_on_b ? b : a;
			return { circle.m_x, circle.m_y, middle };
		};
		const auto triangle = [ & ]( const shape_vertex_t& first, const shape_vertex_t& second, const shape_vertex_t& third ) {
			out[ count * 3 ]     = first;
			out[ count * 3 + 1 ] = second;
			out[ count * 3 + 2 ] = third;
			++count;
		};

		for( std::size_t point = 0; point < outline_points; ++point ) {
			const std::size_t next = point + 1;
			// the middle: from the line between the centres to the fill's edge.
			triangle( centre( point ), ring( point, 0 ), ring( next, 0 ) );
			if( outline[ point ].m_on_b != outline[ next % outline_points ].m_on_b )
				triangle( centre( point ), ring( next, 0 ), centre( next ) );
			for( std::size_t level = 0; level < 3; ++level ) {
				triangle( ring( point, level ), ring( point, level + 1 ), ring( next, level + 1 ) );
				triangle( ring( point, level ), ring( next, level + 1 ), ring( next, level ) );
			}
		}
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

		screen_line_t*  out       = lines->write_buffer( );
		shape_vertex_t* vertices  = lines->write_triangles( );
		std::size_t     count     = 0;
		std::size_t     triangles = 0;
		const float     scale     = pixel_scale( view, width, height );
		// a segment that passes behind the camera is cut there.
		const auto add = [ & ]( const vector_t& from, const vector_t& to, std::uint32_t colour ) {
			float x0, y0, x1, y1;
			if( count < ScreenLines::capacity && segment_to_screen( view, from, to, width, height, x0, y0, x1, y1 ) )
				out[ count++ ] = { x0, y0, x1, y1, colour };
		};
		// a world ball on the screen; false when it isn't wholly in front.
		const auto circle = [ & ]( const vector_t& centre, float radius, screen_circle_t& on_screen ) {
			float depth = 0;
			if( !world_to_screen( view, centre, width, height, on_screen.m_x, on_screen.m_y, depth ) || depth < radius )
				return false;
			on_screen.m_radius = radius * scale / depth;
			return true;
		};
		for( std::size_t index = 0; index < m_count; ++index ) {
			const shape_t& shape = m_shapes[ index ];
			switch( shape.m_kind ) {
			case shape_kind_t::line:
				add( shape.m_a, shape.m_b, shape.m_colour );
				break;
			case shape_kind_t::text: {
				float x = 0, y = 0;
				if( world_to_screen( view, shape.m_a, width, height, x, y ) )
					add_label( out, count, shape.m_text, x, y, shape.m_colour );
				break;
			}
			case shape_kind_t::box: {
				vector_t edges[ 12 ][ 2 ];
				box_edges( shape.m_a, shape.m_b, shape.m_yaw, edges );
				for( const auto& edge : edges )
					add( edge[ 0 ], edge[ 1 ], shape.m_colour );
				break;
			}
			case shape_kind_t::capsule: {
				screen_circle_t a{ }, b{ };
				if( circle( shape.m_a, shape.m_size_a, a ) && circle( shape.m_b, shape.m_size_a, b ) )
					add_capsule_triangles( vertices, triangles, ScreenLines::triangle_capacity, a, b, shape.m_colour, shape.m_colour_b );
				break;
			}
			case shape_kind_t::ribbon: {
				// half its width either side of the middle, at least a pixel,
				// across the way it runs on the screen.
				screen_circle_t from{ }, to{ };
				if( triangles + 4 > ScreenLines::triangle_capacity || !circle( shape.m_a, shape.m_size_a * 0.5f, from ) || !circle( shape.m_b, shape.m_size_b * 0.5f, to ) )
					break;
				const float dx = to.m_x - from.m_x, dy = to.m_y - from.m_y;
				const float length = std::sqrt( dx * dx + dy * dy );
				if( length < 0.01f )
					break;
				const float          from_half = std::fmax( from.m_radius, 1.0f );
				const float          to_half   = std::fmax( to.m_radius, 1.0f );
				const float          nx = -dy / length, ny = dx / length;
				const shape_vertex_t corners[ 6 ]{
				    { from.m_x + nx * from_half, from.m_y + ny * from_half, shape.m_colour & 0x00FFFFFFu },
				    { from.m_x, from.m_y, shape.m_colour },
				    { from.m_x - nx * from_half, from.m_y - ny * from_half, shape.m_colour & 0x00FFFFFFu },
				    { to.m_x + nx * to_half, to.m_y + ny * to_half, shape.m_colour_b & 0x00FFFFFFu },
				    { to.m_x, to.m_y, shape.m_colour_b },
				    { to.m_x - nx * to_half, to.m_y - ny * to_half, shape.m_colour_b & 0x00FFFFFFu },
				};
				static constexpr std::uint8_t order[ 12 ]{ 0, 1, 4, 0, 4, 3, 1, 2, 5, 1, 5, 4 };
				for( std::size_t corner = 0; corner < 12; ++corner )
					vertices[ triangles * 3 + corner ] = corners[ order[ corner ] ];
				triangles += 4;
				break;
			}
			}
		}
		lines->publish( count, triangles );
		m_showing = count != 0 || triangles != 0;
	}
}
