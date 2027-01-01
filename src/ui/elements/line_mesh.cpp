#include "line_mesh.h"

#include <algorithm>
#include <cmath>

namespace p2sr {
	namespace {
		// a join's offset may grow this much past half the line's width.
		constexpr float miter_limit{ 3.0f };

		const Rml::ColourbPremultiplied none{ 0, 0 };

		Rml::Vector2f normalized( Rml::Vector2f value ) noexcept {
			const float length = std::sqrt( value.x * value.x + value.y * value.y );
			return length > 0.0f ? Rml::Vector2f{ value.x / length, value.y / length } : Rml::Vector2f{ 0.0f, -1.0f };
		}

		// two triangles over four vertices given row by row.
		void add_quad( Rml::Mesh& mesh, int a, int b, int c, int d ) {
			mesh.indices.insert( mesh.indices.end( ), { a, b, c, c, b, d } );
		}

		void add_vertex( Rml::Mesh& mesh, Rml::Vector2f position, Rml::ColourbPremultiplied colour ) {
			mesh.vertices.push_back( { position, colour, { 0.0f, 0.0f } } );
		}
	}

	void add_line( Rml::Mesh& mesh, const Rml::Vector2f* points, std::size_t count, const line_look_t& look ) {
		const int   first = static_cast< int >( mesh.vertices.size( ) );
		const float half  = look.m_width * 0.5f;

		if( count < 2 )
			return;

		for( std::size_t index = 0; index < count; ++index ) {
			// the directions into the point and out of it; the line's ends have only one.
			const Rml::Vector2f at     = points[ index ];
			const Rml::Vector2f before = index > 0 ? normalized( at - points[ index - 1 ] )
			                                       : normalized( points[ index + 1 ] - at );
			const Rml::Vector2f after  = index + 1 < count ? normalized( points[ index + 1 ] - at ) : before;

			// each point's offset across the line, mitred between its two segments so the width stays even through a bend.
			const Rml::Vector2f across = normalized( { -( before.y + after.y ), before.x + after.x } );
			const float         cosine = std::max( std::fabs( across.x * -before.y + across.y * before.x ), 1.0f / miter_limit );
			const float         inner  = std::max( half - soft_edge * 0.5f, 0.0f ) / cosine;
			const float         outer  = ( half + soft_edge * 0.5f ) / cosine;

			add_vertex( mesh, at + across * outer, none );
			add_vertex( mesh, at + across * inner, look.m_colour );
			add_vertex( mesh, at - across * inner, look.m_colour );
			add_vertex( mesh, at - across * outer, none );

			if( index == 0 )
				continue;

			// joined to the point before it: an edge, the line and an edge.
			const int vertex = first + static_cast< int >( index * 4 );

			for( int strip = 0; strip < 3; ++strip )
				add_quad( mesh, vertex - 4 + strip, vertex + strip, vertex - 3 + strip, vertex + 1 + strip );
		}
	}

	void add_area( Rml::Mesh& mesh, const Rml::Vector2f* points, std::size_t count, float bottom,
	               Rml::ColourbPremultiplied colour ) {
		const float inner = bottom - soft_edge * 0.5f;
		const float outer = bottom + soft_edge * 0.5f;

		for( std::size_t index = 0; index < count; ++index ) {
			const Rml::Vector2f at     = points[ index ];
			const int           vertex = static_cast< int >( mesh.vertices.size( ) );

			add_vertex( mesh, { at.x, std::min( at.y, inner ) }, colour );
			add_vertex( mesh, { at.x, inner }, colour );
			add_vertex( mesh, { at.x, outer }, none );

			if( index == 0 )
				continue;

			// joined to the point before it: the area and its lower edge.
			add_quad( mesh, vertex - 3, vertex, vertex - 2, vertex + 1 );
			add_quad( mesh, vertex - 2, vertex + 1, vertex - 1, vertex + 2 );
		}
	}

	void add_box( Rml::Mesh& mesh, Rml::Vector2f from, Rml::Vector2f to, Rml::ColourbPremultiplied colour ) {
		// one thinner than the fade keeps its middle.
		const Rml::Vector2f half   = ( to - from ) * 0.5f;
		const Rml::Vector2f middle = from + half;
		const Rml::Vector2f inner{ std::max( half.x - soft_edge * 0.5f, 0.0f ), std::max( half.y - soft_edge * 0.5f, 0.0f ) };
		const Rml::Vector2f outer{ half.x + soft_edge * 0.5f, half.y + soft_edge * 0.5f };
		const int           first = static_cast< int >( mesh.vertices.size( ) );

		// its corners around it, each inside one with the one it fades to.
		const Rml::Vector2f corners[]{ { -1.0f, -1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f } };

		for( const Rml::Vector2f& corner : corners ) {
			add_vertex( mesh, middle + corner * inner, colour );
			add_vertex( mesh, middle + corner * outer, none );
		}

		add_quad( mesh, first, first + 2, first + 6, first + 4 );

		for( int side = 0; side < 4; ++side ) {
			const int from_corner = first + side * 2;
			const int to_corner   = first + ( side + 1 ) % 4 * 2;
			add_quad( mesh, from_corner, to_corner, from_corner + 1, to_corner + 1 );
		}
	}
}
