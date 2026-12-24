#include "world_shapes.h"

#include "maths.h"

#include <algorithm>
#include <cmath>

namespace p2sr {
	namespace {
		// the box's corners after its turn. bit 0 of the index is +x, bit 1 +y, bit 2 +z.
		void box_corners( const world_box_t& box, vector_t ( &corners )[ 8 ] ) noexcept {
			// each corner is half the size away from the centre, turned around the up axis.
			const float radians = box.m_yaw * pi / 180.0f;
			const float cosine  = std::cos( radians );
			const float sine    = std::sin( radians );

			for( int index = 0; index < 8; ++index ) {
				const float x = ( index & 1 ? 0.5f : -0.5f ) * box.m_size.m_x;
				const float y = ( index & 2 ? 0.5f : -0.5f ) * box.m_size.m_y;
				const float z = ( index & 4 ? 0.5f : -0.5f ) * box.m_size.m_z;

				corners[ index ].m_x = box.m_centre.m_x + x * cosine - y * sine;
				corners[ index ].m_y = box.m_centre.m_y + x * sine + y * cosine;
				corners[ index ].m_z = box.m_centre.m_z + z;
			}
		}

		// a capsule as rings of vertices around its outline, from the fill's inner edge out to the feather.
		struct capsule_rings_t {
			static constexpr std::size_t count{ 4 };

			const screen_circle_t& m_a;
			const screen_circle_t& m_b;
			outline_point_t        m_outline[ outline_points ];

			// pixels from the outline, inward negative.
			float         m_offsets[ count ];
			std::uint32_t m_colours[ count ];
			std::uint32_t m_middle;  // the colour along the line between the centres

			const outline_point_t& outline( std::size_t point ) const noexcept {
				return m_outline[ point % outline_points ];
			}

			const screen_circle_t& circle( std::size_t point ) const noexcept {
				return outline( point ).m_on_b ? m_b : m_a;
			}

			shape_vertex_t at( std::size_t point, std::size_t ring ) const noexcept {
				const outline_point_t& edge   = outline( point );
				const float            offset = m_offsets[ ring ];

				shape_vertex_t vertex{ };
				vertex.m_x      = edge.m_x + edge.m_nx * offset;
				vertex.m_y      = edge.m_y + edge.m_ny * offset;
				vertex.m_z      = circle( point ).m_depth;
				vertex.m_colour = m_colours[ ring ];

				return vertex;
			}

			shape_vertex_t centre( std::size_t point ) const noexcept {
				const screen_circle_t& from = circle( point );

				shape_vertex_t vertex{ };
				vertex.m_x      = from.m_x;
				vertex.m_y      = from.m_y;
				vertex.m_z      = from.m_depth;
				vertex.m_colour = m_middle;

				return vertex;
			}
		};
	}

	std::uint32_t mix_colour( std::uint32_t from, std::uint32_t to, float progress ) noexcept {
		if( progress >= 1.0f || from == to )
			return to;

		std::uint32_t result = 0;

		for( int shift = 0; shift < 32; shift += 8 ) {
			const float start = static_cast< float >( ( from >> shift ) & 0xFFu );
			const float end   = static_cast< float >( ( to >> shift ) & 0xFFu );

			result |= static_cast< std::uint32_t >( start + ( end - start ) * progress + 0.5f ) << shift;
		}

		return result;
	}

	std::uint32_t text_key( const char* text ) noexcept {
		// FNV-1a; never 0, which means no key.
		std::uint32_t hash = 2166136261u;

		for( ; text && *text; ++text )
			hash = ( hash ^ static_cast< std::uint8_t >( *text ) ) * 16777619u;

		return hash ? hash : 1;
	}

	float scene_depth( const depth_map_t& map, float depth, float near ) noexcept {
		// a little toward the camera, but not through the near plane.
		const float closest = near > 0.0f ? near : 1.0f;
		const float nearer  = std::fmax( depth - ( 1.0f + depth * 0.002f ), closest );

		// the buffer keeps a + b / w (world_view.h).
		return std::clamp( map.m_a + map.m_b / nearer, 0.0f, 1.0f );
	}

	// -- boxes in the world --

	void box_edges( const world_box_t& box, vector_t ( &edges )[ 12 ][ 2 ] ) noexcept {
		vector_t corners[ 8 ];
		box_corners( box, corners );

		// every pair of corners that differs in exactly one axis bit.
		int edge = 0;

		for( int from = 0; from < 8; ++from ) {
			for( int bit = 1; bit < 8; bit <<= 1 ) {
				if( from & bit )
					continue;

				edges[ edge ][ 0 ] = corners[ from ];
				edges[ edge ][ 1 ] = corners[ from | bit ];
				++edge;
			}
		}
	}

	void box_faces( const world_box_t& box, vector_t ( &faces )[ 6 ][ 4 ], vector_t ( &normals )[ 6 ] ) noexcept {
		vector_t corners[ 8 ];
		box_corners( box, corners );

		// -x, +x, -y, +y, -z, +z: the corners going round each face.
		static constexpr std::uint8_t rounds[ 6 ][ 4 ]{
		    { 0, 2, 6, 4 },
		    { 1, 5, 7, 3 },
		    { 0, 4, 5, 1 },
		    { 2, 3, 7, 6 },
		    { 0, 1, 3, 2 },
		    { 4, 6, 7, 5 },
		};

		// the box's own axes, turned with it.
		const float    radians = box.m_yaw * pi / 180.0f;
		const float    cosine  = std::cos( radians );
		const float    sine    = std::sin( radians );
		const vector_t axes[ 3 ]{ { cosine, sine, 0.0f }, { -sine, cosine, 0.0f }, { 0.0f, 0.0f, 1.0f } };

		for( int face = 0; face < 6; ++face ) {
			for( int corner = 0; corner < 4; ++corner )
				faces[ face ][ corner ] = corners[ rounds[ face ][ corner ] ];

			const vector_t& axis = axes[ face / 2 ];
			const float     sign = face % 2 ? 1.0f : -1.0f;
			normals[ face ]      = { axis.m_x * sign, axis.m_y * sign, axis.m_z * sign };
		}
	}

	// -- capsules on the screen --

	void capsule_outline( const screen_circle_t& a, const screen_circle_t& b,
	                      outline_point_t ( &points )[ outline_points ] ) noexcept {
		constexpr float step = 2.0f * pi / static_cast< float >( outline_points );

		for( std::size_t index = 0; index < outline_points; ++index ) {
			const float angle = step * static_cast< float >( index );
			const float nx    = std::cos( angle );
			const float ny    = std::sin( angle );

			// the hull's furthest point that way is on the circle whose centre and radius reach furthest. between
			// the two arcs the neighbouring points join along the tangent.
			const float            reach_a = a.m_x * nx + a.m_y * ny + a.m_radius;
			const float            reach_b = b.m_x * nx + b.m_y * ny + b.m_radius;
			const bool             on_b    = reach_b > reach_a;
			const screen_circle_t& circle  = on_b ? b : a;

			outline_point_t& point = points[ index ];
			point.m_x              = circle.m_x + circle.m_radius * nx;
			point.m_y              = circle.m_y + circle.m_radius * ny;
			point.m_nx             = nx;
			point.m_ny             = ny;
			point.m_on_b           = on_b;
		}
	}

	void add_capsule_triangles( overlay::triangle_sink_t& sink, const screen_circle_t& a, const screen_circle_t& b,
	                            std::uint32_t fill, std::uint32_t rim ) noexcept {
		if( !sink.room( capsule_triangles ) )
			return;

		// a small capsule keeps its rings inside its smaller circle.
		const float smaller   = std::min( a.m_radius, b.m_radius );
		const float rim_width = std::clamp( smaller * 0.12f, 1.0f, 3.0f );
		const float inner     = std::min( rim_width + 1.5f, smaller * 0.8f );
		const float rim_inner = std::min( rim_width, inner );

		// the fill's inner edge, the rim's inner and outer edge, and the feather to nothing.
		capsule_rings_t rings{
		    a,
		    b,
		    { },
		    { -inner, -rim_inner, 0.0f, 1.0f },
		    { fill, rim, rim, rim & 0x00FFFFFFu },
		    scale_alpha( fill, 0.25f ),
		};
		capsule_outline( a, b, rings.m_outline );

		for( std::size_t point = 0; point < outline_points; ++point ) {
			const std::size_t next = point + 1;

			// the middle: from the line between the centres to the fill's edge.
			sink.add( rings.centre( point ), rings.at( point, 0 ), rings.at( next, 0 ) );

			// where the outline goes over to the other circle, the piece between the two centres.
			if( rings.outline( point ).m_on_b != rings.outline( next ).m_on_b )
				sink.add( rings.centre( point ), rings.at( next, 0 ), rings.centre( next ) );

			// each ring out to the one after it.
			for( std::size_t ring = 0; ring + 1 < capsule_rings_t::count; ++ring ) {
				sink.add( rings.at( point, ring ), rings.at( point, ring + 1 ), rings.at( next, ring + 1 ) );
				sink.add( rings.at( point, ring ), rings.at( next, ring + 1 ), rings.at( next, ring ) );
			}
		}
	}

	// -- ribbons on the screen --

	namespace {
		// from the middle of a ribbon to its side, for each pixel of half its width.
		struct side_t {
			float m_x;
			float m_y;
		};

		side_t ribbon_side( const ribbon_part_t& part, const ribbon_part_t* joined ) noexcept {
			const side_t own{ -part.m_way_y, part.m_way_x };
			if( !joined )
				return own;

			// halfway between the two ribbons' sides.
			const float x      = own.m_x - joined->m_way_y;
			const float y      = own.m_y + joined->m_way_x;
			const float length = x * x + y * y;

			// a bend of more than 120 degrees would stretch it far out.
			if( length < 1.0f )
				return own;

			return { x * 2.0f / length, y * 2.0f / length };
		}

		// one end of a ribbon: a side, the middle and the other side.
		void ribbon_corners( const screen_circle_t& circle, const side_t& side, std::uint32_t colour,
		                     shape_vertex_t* corners ) noexcept {
			const float         half  = std::fmax( circle.m_radius, 1.0f );
			const std::uint32_t clear = colour & 0x00FFFFFFu;
			const float         x     = side.m_x * half;
			const float         y     = side.m_y * half;

			corners[ 0 ] = { circle.m_x + x, circle.m_y + y, circle.m_depth, clear, 0.0f, 0.0f };
			corners[ 1 ] = { circle.m_x, circle.m_y, circle.m_depth, colour, 0.0f, 0.0f };
			corners[ 2 ] = { circle.m_x - x, circle.m_y - y, circle.m_depth, clear, 0.0f, 0.0f };
		}
	}

	bool find_way( ribbon_part_t& part ) noexcept {
		const float x      = part.m_to.m_x - part.m_from.m_x;
		const float y      = part.m_to.m_y - part.m_from.m_y;
		const float length = std::sqrt( x * x + y * y );
		if( length < 0.01f )
			return false;

		part.m_way_x = x / length;
		part.m_way_y = y / length;

		return true;
	}

	void add_ribbon_triangles( overlay::triangle_sink_t& sink, const ribbon_part_t& part, const ribbon_part_t* before,
	                           const ribbon_part_t* after, std::uint32_t start, std::uint32_t end ) noexcept {
		if( !sink.room( 4 ) )
			return;

		shape_vertex_t corners[ 6 ];
		ribbon_corners( part.m_from, ribbon_side( part, before ), start, corners );
		ribbon_corners( part.m_to, ribbon_side( part, after ), end, corners + 3 );

		// two triangles on each side of the middle.
		static constexpr std::uint8_t order[ 4 ][ 3 ]{ { 0, 1, 4 }, { 0, 4, 3 }, { 1, 2, 5 }, { 1, 5, 4 } };

		for( const auto& triangle : order )
			sink.add( corners[ triangle[ 0 ] ], corners[ triangle[ 1 ] ], corners[ triangle[ 2 ] ] );
	}

	// -- rects on whole pixels --

	std::size_t cover_spans( float from, float to, cover_span_t ( &out )[ 3 ] ) noexcept {
		if( !( to > from ) )
			return 0;

		// within one pixel: that pixel, as much as it covers.
		const float first = std::floor( from );
		const float last  = std::ceil( to );
		if( last - first <= 1.0f ) {
			out[ 0 ] = { first, last, to - from };
			return 1;
		}

		// else the part of a pixel before the whole ones, the whole ones, and the part after them.
		const float inner_from = std::ceil( from );
		const float inner_to   = std::floor( to );
		std::size_t count      = 0;

		if( inner_from > from )
			out[ count++ ] = { first, inner_from, inner_from - from };

		if( inner_to > inner_from )
			out[ count++ ] = { inner_from, inner_to, 1.0f };

		if( to > inner_to )
			out[ count++ ] = { inner_to, last, to - inner_to };

		return count;
	}

	bool view_centre( const screen_view_t& area, float screen_width, float screen_height, std::int32_t& x,
	                  std::int32_t& y ) noexcept {
		// is it a view at all, and all of it on the screen?
		if( area.m_width < 2.0f || area.m_height < 2.0f )
			return false;

		if( area.m_x < 0.0f || area.m_y < 0.0f )
			return false;

		if( area.m_x + area.m_width > screen_width || area.m_y + area.m_height > screen_height )
			return false;

		// both centres are the pixel at half the size, rounded down.
		const float centre_x = area.m_x + std::floor( area.m_width * 0.5f );
		const float centre_y = area.m_y + std::floor( area.m_height * 0.5f );
		x                    = static_cast< std::int32_t >( centre_x - std::floor( screen_width * 0.5f ) );
		y                    = static_cast< std::int32_t >( centre_y - std::floor( screen_height * 0.5f ) );

		return true;
	}
}
