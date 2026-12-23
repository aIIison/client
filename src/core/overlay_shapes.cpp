#include "overlay_shapes.h"

#include <cmath>

namespace p2sr {
	std::uint32_t scale_alpha( std::uint32_t colour, float factor ) noexcept {
		factor = factor < 0.0f ? 0.0f : ( factor > 1.0f ? 1.0f : factor );
		const std::uint32_t alpha =
		    static_cast< std::uint32_t >( static_cast< float >( colour >> 24 ) * factor + 0.5f );

		return ( alpha << 24 ) | ( colour & 0x00FFFFFFu );
	}

	namespace overlay {
		namespace {
			constexpr float pi{ 3.14159265f };

			// the feather: a shape's colour fades to nothing over this many
			// pixels outside its outline.
			constexpr float feather{ 1.0f };
		}

		float ease_out( float progress ) noexcept {
			progress = progress < 0.0f ? 0.0f : ( progress > 1.0f ? 1.0f : progress );
			return 1.0f - ( 1.0f - progress ) * ( 1.0f - progress );
		}

		float smooth( float from, float to, float value ) noexcept {
			float fraction = ( value - from ) / ( to - from );
			fraction       = fraction < 0.0f ? 0.0f : ( fraction > 1.0f ? 1.0f : fraction );

			return fraction * fraction * ( 3.0f - 2.0f * fraction );
		}

		std::uint32_t over( std::uint32_t top, std::uint32_t bottom ) noexcept {
			const float top_alpha    = static_cast< float >( top >> 24 ) / 255.0f;
			const float bottom_alpha = static_cast< float >( bottom >> 24 ) / 255.0f * ( 1.0f - top_alpha );

			const float alpha = top_alpha + bottom_alpha;
			if( alpha <= 0.0f )
				return 0;

			std::uint32_t result = static_cast< std::uint32_t >( alpha * 255.0f + 0.5f ) << 24;

			for( int shift = 0; shift < 24; shift += 8 ) {
				const float channel = ( static_cast< float >( ( top >> shift ) & 0xFFu ) * top_alpha +
				                        static_cast< float >( ( bottom >> shift ) & 0xFFu ) * bottom_alpha ) /
				                      alpha;
				result |= static_cast< std::uint32_t >( channel + 0.5f ) << shift;
			}

			return result;
		}

		bool add_line( triangle_sink_t& sink, float x0, float y0, float x1, float y1, float width, std::uint32_t colour,
		               const line_depth_t* depth ) noexcept {
			if( !sink.room( line_triangles ) )
				return false;

			const float dx = x1 - x0, dy = y1 - y0;
			const float length = std::sqrt( dx * dx + dy * dy );
			if( length < 0.01f )
				return true;

			// thinner than a pixel reads as a fainter pixel.
			if( width < 1.0f ) {
				colour = scale_alpha( colour, width );
				width  = 1.0f;
			}

			const float ux = dx / length, uy = dy / length;
			const float nx = -uy, ny = ux;
			const float half    = width / 2.0f;
			const float start_x = x0 - ux * half, start_y = y0 - uy * half;
			const float end_x = x1 + ux * half, end_y = y1 + uy * half;

			// across the line: nothing, its edge, its other edge, nothing.
			const float         offsets[ 4 ]{ -half - feather, -half, half, half + feather };
			const std::uint32_t clear = colour & 0x00FFFFFFu;
			const std::uint32_t colours[ 4 ]{ clear, colour, colour, clear };

			// a world edge: its depth at either end, and pixels along it
			// from where it starts.
			const float start_z = depth ? depth->m_from : 0.0f, end_z = depth ? depth->m_to : 0.0f;
			const float edge  = depth ? 1.0f : 0.0f;
			const float along = depth ? length + width : 0.0f;
			const auto  at    = [ & ]( bool end, int level ) -> shape_vertex_t {
                return end ? shape_vertex_t{ end_x + nx * offsets[ level ],
                                             end_y + ny * offsets[ level ],
                                             end_z,
                                             colours[ level ],
                                             along,
                                             edge }
				               : shape_vertex_t{ start_x + nx * offsets[ level ],
                                             start_y + ny * offsets[ level ],
                                             start_z,
                                             colours[ level ],
                                             0.0f,
                                             edge };
			};

			for( int level = 0; level < 3; ++level ) {
				sink.add( at( false, level ), at( false, level + 1 ), at( true, level + 1 ) );
				sink.add( at( false, level ), at( true, level + 1 ), at( true, level ) );
			}

			return true;
		}

		void rounded_outline( float left, float top, float right, float bottom, float radius,
		                      edge_point_t ( &points )[ rounded_points ] ) noexcept {
			const float shorter = right - left < bottom - top ? right - left : bottom - top;
			radius              = radius < 0.0f ? 0.0f : ( radius > shorter / 2.0f ? shorter / 2.0f : radius );

			// clockwise on the screen (y down): top left, top right, bottom
			// right, bottom left, each a quarter turn of its own.
			const float centres[ 4 ][ 2 ]{
			    { left + radius, top + radius },
			    { right - radius, top + radius },
			    { right - radius, bottom - radius },
			    { left + radius, bottom - radius },
			};

			std::size_t point = 0;

			for( std::size_t corner = 0; corner < 4; ++corner ) {
				for( std::size_t step = 0; step <= corner_steps; ++step ) {
					const float angle = pi + ( static_cast< float >( corner ) +
					                           static_cast< float >( step ) / static_cast< float >( corner_steps ) ) *
					                             pi / 2.0f;
					const float nx = std::cos( angle ), ny = std::sin( angle );
					points[ point++ ] = { centres[ corner ][ 0 ] + nx * radius, centres[ corner ][ 1 ] + ny * radius,
					                      nx, ny };
				}
			}
		}

		void circle_outline( float x, float y, float radius, edge_point_t* points, std::size_t count ) noexcept {
			for( std::size_t point = 0; point < count; ++point ) {
				const float angle = 2.0f * pi * static_cast< float >( point ) / static_cast< float >( count );
				const float nx = std::cos( angle ), ny = std::sin( angle );
				points[ point ] = { x + nx * radius, y + ny * radius, nx, ny };
			}
		}

		bool add_shape( triangle_sink_t& sink, const edge_point_t* points, std::size_t count, std::uint32_t fill,
		                std::uint32_t border, float border_width, float depth ) noexcept {
			const bool bordered = border_width > 0.0f && ( border >> 24 ) != 0;
			if( !points || count < 3 || !sink.room( shape_triangles( count, bordered ) ) )
				return false;

			float centre_x = 0, centre_y = 0;

			for( std::size_t point = 0; point < count; ++point ) {
				centre_x += points[ point ].m_x;
				centre_y += points[ point ].m_y;
			}

			centre_x /= static_cast< float >( count );
			centre_y /= static_cast< float >( count );

			// the rings, as offsets from the outline (inward negative): the
			// fill's edge, the outline, the feather's outer edge.
			const float         inset = bordered ? -border_width : 0.0f;
			const std::uint32_t edge  = bordered ? border : fill;
			const auto ring = [ & ]( std::size_t point, float offset, std::uint32_t colour ) -> shape_vertex_t {
				const edge_point_t& at = points[ point % count ];
				return { at.m_x + at.m_nx * offset, at.m_y + at.m_ny * offset, depth, colour, 0.0f, 0.0f };
			};

			const shape_vertex_t centre{ centre_x, centre_y, depth, fill, 0.0f, 0.0f };

			for( std::size_t point = 0; point < count; ++point ) {
				const std::size_t next = point + 1;
				sink.add( centre, ring( point, inset, fill ), ring( next, inset, fill ) );

				if( bordered ) {
					sink.add( ring( point, inset, border ), ring( point, 0.0f, border ), ring( next, 0.0f, border ) );
					sink.add( ring( point, inset, border ), ring( next, 0.0f, border ), ring( next, inset, border ) );
				}

				sink.add( ring( point, 0.0f, edge ), ring( point, feather, edge & 0x00FFFFFFu ),
				          ring( next, feather, edge & 0x00FFFFFFu ) );
				sink.add( ring( point, 0.0f, edge ), ring( next, feather, edge & 0x00FFFFFFu ),
				          ring( next, 0.0f, edge ) );
			}

			return true;
		}

		void layout_labels( label_box_t* boxes, std::size_t count, float gap, float max_shift ) noexcept {
			const auto overlap = [ gap ]( const label_box_t& a, float a_y, const label_box_t& b ) {
				const float b_y = b.m_y - b.m_shift;
				return a.m_x < b.m_x + b.m_width + gap && b.m_x < a.m_x + a.m_width + gap &&
				       a_y < b_y + b.m_height + gap && b_y < a_y + a.m_height + gap;
			};

			for( std::size_t index = 0; index < count; ++index ) {
				label_box_t& box = boxes[ index ];
				float        y   = box.m_y;

				// each move puts it above one placed box, which it then never
				// meets again: at most one move per box before it.
				for( bool moved = true; moved; ) {
					moved = false;

					for( std::size_t before = 0; before < index; ++before ) {
						const label_box_t& placed = boxes[ before ];
						if( placed.m_placed && placed.m_group == box.m_group && overlap( box, y, placed ) ) {
							y     = placed.m_y - placed.m_shift - gap - box.m_height;
							moved = true;
						}
					}
				}

				box.m_shift  = box.m_y - y;
				box.m_placed = box.m_shift <= max_shift;
			}
		}
	}
}
