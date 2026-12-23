#include "overlay_shapes.h"

#include "maths.h"

#include <algorithm>
#include <cmath>

namespace p2sr {
	namespace {
		// a colour's three channels without its alpha: the same colour, fully transparent.
		constexpr std::uint32_t colour_channels{ 0x00FFFFFFu };

		// the feather: a shape's colour fades to nothing over this many pixels outside its outline.
		constexpr float feather{ 1.0f };

		// -- a filled shape --

		// a corner offset pixels out from the outline; negative goes inward.
		shape_vertex_t corner_at( const overlay::edge_point_t& point, float offset, std::uint32_t colour,
		                          float depth ) noexcept {
			return { point.m_x + point.m_nx * offset, point.m_y + point.m_ny * offset, depth, colour, 0.0f, 0.0f };
		}

		// a ring around the shape, between two offsets from its outline.
		struct ring_t {
			float         m_inner;
			float         m_outer;
			std::uint32_t m_inner_colour;
			std::uint32_t m_outer_colour;
		};

		// the ring's piece between two points of the outline.
		void add_ring_piece( overlay::triangle_sink_t& sink, const overlay::edge_point_t& from,
		                     const overlay::edge_point_t& to, const ring_t& ring, float depth ) noexcept {
			const shape_vertex_t from_inner = corner_at( from, ring.m_inner, ring.m_inner_colour, depth );
			const shape_vertex_t from_outer = corner_at( from, ring.m_outer, ring.m_outer_colour, depth );
			const shape_vertex_t to_inner   = corner_at( to, ring.m_inner, ring.m_inner_colour, depth );
			const shape_vertex_t to_outer   = corner_at( to, ring.m_outer, ring.m_outer_colour, depth );

			sink.add( from_inner, from_outer, to_outer );
			sink.add( from_inner, to_outer, to_inner );
		}

		// -- the labels --

		// would the box, moved to top, come closer than gap to one that is placed?
		bool too_close( const overlay::label_box_t& box, float top, const overlay::label_box_t& placed,
		                float gap ) noexcept {
			const float placed_top = placed.m_y - placed.m_shift;

			const bool beside = box.m_x < placed.m_x + placed.m_width + gap && placed.m_x < box.m_x + box.m_width + gap;
			const bool level  = top < placed_top + placed.m_height + gap && placed_top < top + box.m_height + gap;

			return beside && level;
		}
	}

	std::uint32_t scale_alpha( std::uint32_t colour, float factor ) noexcept {
		factor = std::clamp( factor, 0.0f, 1.0f );

		const auto alpha = static_cast< std::uint32_t >( static_cast< float >( colour >> 24 ) * factor + 0.5f );

		return ( alpha << 24 ) | ( colour & colour_channels );
	}

	namespace overlay {
		// -- easing and colours --

		float ease_out( float progress ) noexcept {
			progress = std::clamp( progress, 0.0f, 1.0f );

			return 1.0f - ( 1.0f - progress ) * ( 1.0f - progress );
		}

		float smooth( float from, float to, float value ) noexcept {
			const float fraction = std::clamp( ( value - from ) / ( to - from ), 0.0f, 1.0f );

			return fraction * fraction * ( 3.0f - 2.0f * fraction );
		}

		std::uint32_t over( std::uint32_t top, std::uint32_t bottom ) noexcept {
			// how much of each shows.
			const float top_alpha    = static_cast< float >( top >> 24 ) / 255.0f;
			const float bottom_alpha = static_cast< float >( bottom >> 24 ) / 255.0f * ( 1.0f - top_alpha );
			const float alpha        = top_alpha + bottom_alpha;

			if( alpha <= 0.0f )
				return 0;

			std::uint32_t result = static_cast< std::uint32_t >( alpha * 255.0f + 0.5f ) << 24;

			// red, green and blue, each by its share.
			for( int shift = 0; shift < 24; shift += 8 ) {
				const float channel = ( static_cast< float >( ( top >> shift ) & 0xFFu ) * top_alpha +
				                        static_cast< float >( ( bottom >> shift ) & 0xFFu ) * bottom_alpha ) /
				                      alpha;

				result |= static_cast< std::uint32_t >( channel + 0.5f ) << shift;
			}

			return result;
		}

		// -- lines --

		bool add_line( triangle_sink_t& sink, const screen_line_t& line ) noexcept {
			if( !sink.room( line_triangles ) )
				return false;

			// a point draws nothing.
			const float dx     = line.m_to_x - line.m_from_x;
			const float dy     = line.m_to_y - line.m_from_y;
			const float length = std::sqrt( dx * dx + dy * dy );

			if( length < 0.01f )
				return true;

			// thinner than a pixel reads as a fainter pixel.
			std::uint32_t colour = line.m_colour;
			float         width  = line.m_width;

			if( width < 1.0f ) {
				colour = scale_alpha( colour, width );
				width  = 1.0f;
			}

			// along the line, and across it.
			const float ux = dx / length;
			const float uy = dy / length;
			const float nx = -uy;
			const float ny = ux;

			// the ends reach out by half the width.
			const float half    = width / 2.0f;
			const float start_x = line.m_from_x - ux * half;
			const float start_y = line.m_from_y - uy * half;
			const float end_x   = line.m_to_x + ux * half;
			const float end_y   = line.m_to_y + uy * half;

			// across the line: nothing, its edge, its other edge, nothing.
			const float         offsets[ 4 ]{ -half - feather, -half, half, half + feather };
			const std::uint32_t clear = colour & colour_channels;
			const std::uint32_t colours[ 4 ]{ clear, colour, colour, clear };

			// a world edge: its depth at either end, and pixels along it from where it starts.
			const line_depth_t* depth   = line.m_depth;
			const float         start_z = depth ? depth->m_from : 0.0f;
			const float         end_z   = depth ? depth->m_to : 0.0f;
			const float         edge    = depth ? 1.0f : 0.0f;
			const float         along   = depth ? length + width : 0.0f;

			// the corners at either end.
			shape_vertex_t start[ 4 ];
			shape_vertex_t end[ 4 ];

			for( int level = 0; level < 4; ++level ) {
				const float offset_x = nx * offsets[ level ];
				const float offset_y = ny * offsets[ level ];

				start[ level ] = { start_x + offset_x, start_y + offset_y, start_z, colours[ level ], 0.0f, edge };
				end[ level ]   = { end_x + offset_x, end_y + offset_y, end_z, colours[ level ], along, edge };
			}

			// a feather, the line, and the other feather.
			for( int level = 0; level < 3; ++level ) {
				sink.add( start[ level ], start[ level + 1 ], end[ level + 1 ] );
				sink.add( start[ level ], end[ level + 1 ], end[ level ] );
			}

			return true;
		}

		// -- filled shapes --

		void rounded_outline( float left, float top, float right, float bottom, float radius,
		                      edge_point_t ( &points )[ rounded_points ] ) noexcept {
			// the corners take at most half the shorter side.
			const float shorter = right - left < bottom - top ? right - left : bottom - top;

			if( radius < 0.0f )
				radius = 0.0f;
			else if( radius > shorter / 2.0f )
				radius = shorter / 2.0f;

			// clockwise on the screen (y down): top left, top right, bottom right, bottom left, each a quarter turn of
			// its own.
			const float centres[ 4 ][ 2 ]{
			    { left + radius, top + radius },
			    { right - radius, top + radius },
			    { right - radius, bottom - radius },
			    { left + radius, bottom - radius },
			};

			std::size_t point = 0;

			for( std::size_t corner = 0; corner < 4; ++corner ) {
				for( std::size_t step = 0; step <= corner_steps; ++step ) {
					// how many quarter turns from the outline's start.
					const float turned = static_cast< float >( corner ) +
					                     static_cast< float >( step ) / static_cast< float >( corner_steps );

					const float angle = pi + turned * pi / 2.0f;
					const float nx    = std::cos( angle );
					const float ny    = std::sin( angle );

					points[ point++ ] = { centres[ corner ][ 0 ] + nx * radius, centres[ corner ][ 1 ] + ny * radius,
					                      nx, ny };
				}
			}
		}

		void circle_outline( float x, float y, float radius, edge_point_t* points, std::size_t count ) noexcept {
			for( std::size_t point = 0; point < count; ++point ) {
				const float angle = 2.0f * pi * static_cast< float >( point ) / static_cast< float >( count );
				const float nx    = std::cos( angle );
				const float ny    = std::sin( angle );

				points[ point ] = { x + nx * radius, y + ny * radius, nx, ny };
			}
		}

		bool add_shape( triangle_sink_t& sink, const edge_point_t* points, std::size_t count,
		                const shape_paint_t& paint ) noexcept {
			const bool bordered = paint.m_border_width > 0.0f && ( paint.m_border >> 24 ) != 0;

			if( !points || count < 3 || !sink.room( shape_triangles( count, bordered ) ) )
				return false;

			// the middle, which the fill fans out from.
			float centre_x = 0;
			float centre_y = 0;

			for( std::size_t point = 0; point < count; ++point ) {
				centre_x += points[ point ].m_x;
				centre_y += points[ point ].m_y;
			}

			centre_x /= static_cast< float >( count );
			centre_y /= static_cast< float >( count );

			const shape_vertex_t centre{ centre_x, centre_y, paint.m_depth, paint.m_fill, 0.0f, 0.0f };

			// from the inside out: the fill's edge, the border up to the outline, and the feather.
			const float         inset = bordered ? -paint.m_border_width : 0.0f;
			const std::uint32_t edge  = bordered ? paint.m_border : paint.m_fill;
			const ring_t        border{ inset, 0.0f, paint.m_border, paint.m_border };
			const ring_t        fade{ 0.0f, feather, edge, edge & colour_channels };

			// all three, between each point and the next.
			for( std::size_t point = 0; point < count; ++point ) {
				const edge_point_t& from = points[ point ];
				const edge_point_t& to   = points[ ( point + 1 ) % count ];

				sink.add( centre, corner_at( from, inset, paint.m_fill, paint.m_depth ),
				          corner_at( to, inset, paint.m_fill, paint.m_depth ) );

				if( bordered )
					add_ring_piece( sink, from, to, border, paint.m_depth );

				add_ring_piece( sink, from, to, fade, paint.m_depth );
			}

			return true;
		}

		// -- the labels --

		void layout_labels( label_box_t* boxes, std::size_t count, float gap, float max_shift ) noexcept {
			for( std::size_t index = 0; index < count; ++index ) {
				label_box_t& box = boxes[ index ];
				float        top = box.m_y;

				// each move puts it above one placed box, which it then never meets again: at most one move per box
				// before it.
				for( bool moved = true; moved; ) {
					moved = false;

					for( std::size_t before = 0; before < index; ++before ) {
						const label_box_t& placed = boxes[ before ];

						if( !placed.m_placed || placed.m_group != box.m_group || !too_close( box, top, placed, gap ) )
							continue;

						top   = placed.m_y - placed.m_shift - gap - box.m_height;
						moved = true;
					}
				}

				box.m_shift  = box.m_y - top;
				box.m_placed = box.m_shift <= max_shift;
			}
		}
	}
}
