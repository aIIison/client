#include "crosshair_shapes.h"

#include "colour.h"

#include <algorithm>
#include <cmath>

namespace p2sr::crosshair {
	namespace {
		// the quickhud's sizes at scale 1, in pixels.
		constexpr float quickhud_height{ 20.0f };    // a bracket's or bar's height
		constexpr float quickhud_thickness{ 2.0f };  // a bracket's lines
		constexpr float quickhud_tick{ 5.0f };       // a bracket's top and bottom
		constexpr float quickhud_bar{ 4.0f };        // a bar's width
		constexpr float quickhud_square{ 6.0f };     // a square's side
		constexpr float quickhud_border{ 1.0f };     // an outline's width

		// the keys of each part, apart for each side, the crosshair and the quickhud.
		constexpr std::uint32_t crosshair_key{ 1 };
		constexpr std::uint32_t outline_key{ 16 };
		constexpr std::uint32_t quickhud_key{ 100 };
		constexpr std::uint32_t side_keys{ 20 };

		std::uint32_t alpha_of( std::uint32_t colour ) noexcept {
			return colour >> 24;
		}

		void add_rect( rect_list_t& out, const rect_t& rect ) noexcept {
			if( rect.m_width > 0.0f && rect.m_height > 0.0f )
				out.add( rect );
		}

		// half a length: whole pixels, rounded down, with Point scaling.
		float half( float length, scaling_t scaling ) noexcept {
			return scaling == scaling_t::point ? std::floor( length * 0.5f ) : length * 0.5f;
		}

		// a rect's outline as four rects that don't overlap, so a colour
		// with alpha is even all round. their keys count up from the rect's.
		void add_frame( rect_list_t& out, const rect_t& rect, float border, scaling_t scaling ) noexcept {
			// too small for a hole in it: filled.
			border = std::min( { border, half( rect.m_width, scaling ), half( rect.m_height, scaling ) } );
			if( border <= 0.0f ) {
				add_rect( out, rect );
				return;
			}

			const auto& [ x, y, width, height, colour, key ] = rect;
			const float right                                = x + width - border;
			const float bottom                               = y + height - border;
			const float between                              = height - 2 * border;

			add_rect( out, { x, y, width, border, colour, key } );
			add_rect( out, { x, bottom, width, border, colour, key + 1 } );
			add_rect( out, { x, y + border, border, between, colour, key + 2 } );
			add_rect( out, { right, y + border, border, between, colour, key + 3 } );
		}

		// how much of the pixel at a whole coordinate a rect covers along one axis.
		float covered( std::int32_t at, float from, float to ) noexcept {
			const float start = std::max( static_cast< float >( at ), from );
			const float end   = std::min( static_cast< float >( at + 1 ), to );

			return std::max( end - start, 0.0f );
		}

		// a colour over one pixel of the image, both straight alpha.
		void blend_colour( std::uint8_t* pixel, const float ( &colour )[ 3 ], float alpha ) noexcept {
			const float below = static_cast< float >( pixel[ 3 ] ) / 255.0f;
			const float shown = alpha + below * ( 1.0f - alpha );

			for( int channel = 0; channel < 3; ++channel ) {
				const float under = static_cast< float >( pixel[ channel ] ) * below * ( 1.0f - alpha );
				const float value = ( colour[ channel ] * alpha + under ) / shown;
				pixel[ channel ]  = static_cast< std::uint8_t >( std::lround( std::clamp( value, 0.0f, 255.0f ) ) );
			}

			pixel[ 3 ] = static_cast< std::uint8_t >( std::lround( shown * 255.0f ) );
		}
	}

	bool rect_list_t::add( const rect_t& rect ) noexcept {
		if( m_count >= m_rects.size( ) )
			return false;

		m_rects[ m_count++ ] = rect;
		return true;
	}

	std::int32_t scaled_pixels( float value, float scale, std::int32_t minimum ) noexcept {
		if( !( value > 0.0f ) )
			return 0;

		const auto pixels = static_cast< std::int32_t >( std::lround( value * scale ) );
		return std::max( pixels, minimum );
	}

	float scaled_length( float value, float scale, scaling_t scaling, std::int32_t minimum ) noexcept {
		if( !( value > 0.0f ) || !( scale > 0.0f ) )
			return 0.0f;

		return scaling == scaling_t::point ? static_cast< float >( scaled_pixels( value, scale, minimum ) )
		                                   : value * scale;
	}

	void crosshair_rects( const crosshair_options_t& options, float scale, rect_list_t& out ) noexcept {
		out.m_count = 0;

		// the sizes on the screen.
		const scaling_t scaling   = options.m_scaling;
		const float     size      = scaled_length( options.m_size, scale, scaling );
		const float     gap       = scaled_length( options.m_gap, scale, scaling, 0 );
		const float     outline   = scaled_length( options.m_outline, scale, scaling );
		float           thickness = scaled_length( options.m_thickness, scale, scaling );

		if( scaling == scaling_t::point )
			thickness = std::max( thickness, 1.0f );

		if( !( thickness > 0.0f ) )
			return;

		// the centre block, thickness wide: round the centre pixel's middle when the
		// thickness rounded up is odd, round its top-left corner when even, so whole
		// sizes stay on whole pixels. the arms keep gap pixels from it.
		const float middle = static_cast< std::int32_t >( std::ceil( thickness ) ) % 2 == 1 ? 0.5f : 0.0f;
		const float near   = middle - thickness * 0.5f;
		const float far    = near + thickness;

		struct part_t {
			float m_x;
			float m_y;
			float m_width;
			float m_height;
			bool  m_shown;
		};

		// which parts does the style have?
		const bool arms    = options.m_style != crosshair_style_t::dot && size > 0.0f;
		const bool top_arm = arms && options.m_style != crosshair_style_t::t_shape;
		const bool dot     = options.m_centre_dot || options.m_style == crosshair_style_t::dot;

		const part_t parts[]{
		    { near - gap - size, near, size, thickness, arms },     // left
		    { far + gap, near, size, thickness, arms },             // right
		    { near, near - gap - size, thickness, size, top_arm },  // top
		    { near, far + gap, thickness, size, arms },             // bottom
		    { near, near, thickness, thickness, dot },
		};

		// the outline first: black, as opaque as the crosshair.
		const std::uint32_t edge = options.m_colour & 0xFF000000u;

		if( outline > 0.0f && alpha_of( options.m_colour ) != 0 ) {
			for( std::uint32_t index = 0; index < std::size( parts ); ++index ) {
				const part_t& part = parts[ index ];
				if( part.m_shown )
					add_rect( out, { part.m_x - outline, part.m_y - outline, part.m_width + 2 * outline,
					                 part.m_height + 2 * outline, edge, outline_key + index } );
			}
		}

		// the parts over it.
		for( std::uint32_t index = 0; index < std::size( parts ); ++index ) {
			const part_t& part = parts[ index ];
			if( part.m_shown )
				add_rect( out, { part.m_x, part.m_y, part.m_width, part.m_height, options.m_colour,
				                 crosshair_key + index } );
		}
	}

	void stock_crosshair_rects( float scale, rect_list_t& out ) noexcept {
		const float away = std::round( std::floor( stock_crosshair_pixels * 0.5f ) * scale );
		const float at[ 5 ][ 2 ]{ { 0.0f, 0.0f }, { -away, 0.0f }, { away, 0.0f }, { 0.0f, -away }, { 0.0f, away } };
		out.m_count = 0;

		for( std::uint32_t index = 0; index < std::size( at ); ++index )
			add_rect( out, { at[ index ][ 0 ], at[ index ][ 1 ], 1.0f, 1.0f, 0xFFFFFFFFu, crosshair_key + index } );
	}

	void quickhud_rects( const quickhud_options_t& options, const quickhud_state_t& state, float scale,
	                     rect_list_t& out ) noexcept {
		out.m_count = 0;

		// no gun to show.
		if( !state.m_held )
			return;

		// the sizes on the screen.
		const scaling_t scaling   = options.m_scaling;
		const float     reach     = scaled_length( quickhud_reach, scale, scaling );
		const float     height    = scaled_length( quickhud_height, scale, scaling );
		const float     thickness = scaled_length( quickhud_thickness, scale, scaling );
		const float     tick      = scaled_length( quickhud_tick, scale, scaling );
		const float     bar       = scaled_length( quickhud_bar, scale, scaling );
		const float     square    = scaled_length( quickhud_square, scale, scaling );
		const float     border    = scaled_length( quickhud_border, scale, scaling );
		const float     top       = -half( height, scaling );

		for( int side = 0; side < 2; ++side ) {
			if( !state.m_can_fire[ side ] )
				continue;

			// a portal the gun can fire: which side, colour and state?
			const bool          placed = state.m_placed[ side ];
			const bool          left   = side == 0;
			const std::uint32_t colour = left ? options.m_blue : options.m_orange;
			const std::uint32_t key    = quickhud_key + static_cast< std::uint32_t >( side ) * side_keys;

			// where a shape this wide starts, on its side of the centre pixel.
			const auto from = [ & ]( float width ) { return left ? -reach - width : reach + 1.0f; };

			switch( options.m_style ) {
			case quickhud_style_t::brackets: {
				// an unplaced portal's bracket is a third as opaque.
				const auto          faint = static_cast< std::int32_t >( alpha_of( colour ) / 3 );
				const std::uint32_t shown = placed ? colour : with_alpha( colour, faint );
				const float         x     = from( thickness );

				// the ticks point in, toward the centre.
				const float tick_x = left ? x : x + thickness - tick;
				add_rect( out, { x, top, thickness, height, shown, key } );
				add_rect( out, { tick_x, top, tick, thickness, shown, key + 1 } );
				add_rect( out, { tick_x, top + height - thickness, tick, thickness, shown, key + 2 } );
				break;
			}
			case quickhud_style_t::bars:
				if( placed )
					add_rect( out, { from( bar ), top, bar, height, colour, key + 4 } );
				else
					add_frame( out, { from( bar ), top, bar, height, colour, key + 8 }, border, scaling );

				break;
			case quickhud_style_t::squares:
				if( placed )
					add_rect( out, { from( square ), -half( square, scaling ), square, square, colour, key + 4 } );
				else
					add_frame( out, { from( square ), -half( square, scaling ), square, square, colour, key + 8 }, border,
					           scaling );

				break;
			}
		}
	}

	bool parse_colour( const char* text, std::uint32_t& out ) noexcept {
		rgba_t colour{ };
		if( !parse_hex_colour( text, colour ) )
			return false;

		out = static_cast< std::uint32_t >( colour.m_a ) << 24 | static_cast< std::uint32_t >( colour.m_r ) << 16 |
		      static_cast< std::uint32_t >( colour.m_g ) << 8 | colour.m_b;

		return true;
	}

	namespace {
		// one rect of the crosshair, whose centre is the image's.
		void fill_rect( const rect_t& rect, std::int32_t side, std::uint8_t* rgba ) noexcept {
			const std::int32_t centre = side / 2;
			const float        x0     = rect.m_x + static_cast< float >( centre );
			const float        y0     = rect.m_y + static_cast< float >( centre );
			const float        x1     = x0 + rect.m_width;
			const float        y1     = y0 + rect.m_height;

			// the pixels it touches, inside the image.
			const std::int32_t left   = std::max( static_cast< std::int32_t >( std::floor( x0 ) ), 0 );
			const std::int32_t top    = std::max( static_cast< std::int32_t >( std::floor( y0 ) ), 0 );
			const std::int32_t right  = std::min( static_cast< std::int32_t >( std::ceil( x1 ) ), side );
			const std::int32_t bottom = std::min( static_cast< std::int32_t >( std::ceil( y1 ) ), side );

			const float rect_alpha = static_cast< float >( alpha_of( rect.m_colour ) ) / 255.0f;
			const float colour[ 3 ]{
			    static_cast< float >( rect.m_colour >> 16 & 0xFF ),
			    static_cast< float >( rect.m_colour >> 8 & 0xFF ),
			    static_cast< float >( rect.m_colour & 0xFF ),
			};

			// a pixel it covers in part shows that part of its alpha.
			for( std::int32_t y = top; y < bottom; ++y ) {
				for( std::int32_t x = left; x < right; ++x ) {
					const float alpha = rect_alpha * covered( x, x0, x1 ) * covered( y, y0, y1 );
					if( alpha > 0.0f )
						blend_colour( rgba + pixel_offset( x, y, side ), colour, alpha );
				}
			}
		}
	}

	namespace {
		struct corner_t {
			float m_x;
			float m_y;
		};

		// the blue blade's edge in the game, read off a picture of it: up its outer side and back down the inner one. the
		// orange one is the same, turned by half a circle.
		constexpr corner_t blade[]{
		    { -28.0f, 21.0f },
		    { -28.5f, 5.0f },
		    { -27.0f, -10.0f },
		    { -24.0f, -20.0f },
		    { -20.0f, -29.0f },
		    { -15.0f, -36.0f },
		    { -9.0f, -40.5f },
		    { -1.0f, -42.5f },
		    { 7.0f, -41.0f },
		    { 12.0f, -38.0f },
		    { 15.0f, -34.0f },
		    { 14.0f, -32.5f },
		    { 9.0f, -34.0f },
		    { 4.0f, -35.5f },
		    { -1.0f, -35.0f },
		    { -6.0f, -31.5f },
		    { -11.0f, -26.0f },
		    { -16.0f, -18.0f },
		    { -20.0f, -9.0f },
		    { -22.5f, 0.0f },
		    { -23.5f, 10.0f },
		    { -24.0f, 21.0f },
		};

		// how far the blades reach from the centre, in pixels at their stock size.
		constexpr float stock_indicator_reach{ 42.5f };

		// how far a point is inside the blade, or outside it below 0. further away than margin it is just outside: most of
		// the pixels of a large crosshair.
		float depth_in_blade( float x, float y, float margin ) noexcept {
			if( x < -28.5f - margin || x > 15.0f + margin || y < -42.5f - margin || y > 21.0f + margin )
				return -margin;

			float nearest = 1e9f;  // squared
			bool  inside  = false;

			for( std::size_t index = 0; index < std::size( blade ); ++index ) {
				const corner_t& from = blade[ index ];
				const corner_t& to   = blade[ ( index + 1 ) % std::size( blade ) ];
				const float     dx   = to.m_x - from.m_x;
				const float     dy   = to.m_y - from.m_y;

				// the edge's point closest to it.
				const float along  = ( ( x - from.m_x ) * dx + ( y - from.m_y ) * dy ) / ( dx * dx + dy * dy );
				const float part   = std::clamp( along, 0.0f, 1.0f );
				const float away_x = from.m_x + part * dx - x;
				const float away_y = from.m_y + part * dy - y;
				nearest            = std::min( nearest, away_x * away_x + away_y * away_y );

				// a line to the right of it crosses the edge.
				if( ( from.m_y > y ) != ( to.m_y > y ) && x < from.m_x + ( y - from.m_y ) * dx / dy )
					inside = !inside;
			}

			const float depth = std::sqrt( nearest );
			return inside ? depth : -depth;
		}
	}

	void rasterize_stock_indicator( float scale, std::int32_t side, std::uint8_t* rgba ) noexcept {
		if( !rgba || side <= 0 || !( scale > 0.0f ) )
			return;

		constexpr float blue[ 3 ]{ 106.0f, 155.0f, 216.0f };
		constexpr float orange[ 3 ]{ 212.0f, 146.0f, 84.0f };
		const float     centre = static_cast< float >( side / 2 );
		const float     margin = 1.0f / scale;

		// the pixels they reach, inside the image.
		const auto         reach = static_cast< std::int32_t >( std::ceil( stock_indicator_reach * scale ) ) + 1;
		const std::int32_t from  = std::max( side / 2 - reach, 0 );
		const std::int32_t to    = std::min( side / 2 + reach, side );

		for( std::int32_t y = from; y < to; ++y ) {
			for( std::int32_t x = from; x < to; ++x ) {
				const float at_x = ( static_cast< float >( x ) + 0.5f - centre ) / scale;
				const float at_y = ( static_cast< float >( y ) + 0.5f - centre ) / scale;

				// the blue one's whole face; of the orange one the edge, a pixel wide.
				const float blue_depth   = depth_in_blade( at_x, at_y, margin ) * scale;
				const float orange_depth = depth_in_blade( -at_x, -at_y, margin ) * scale;
				const float filled       = std::clamp( blue_depth + 0.5f, 0.0f, 1.0f );
				const float outline      = std::clamp( orange_depth + 0.5f, 0.0f, 1.0f ) -
				                      std::clamp( orange_depth + 0.5f - scale, 0.0f, 1.0f );

				std::uint8_t* const pixel = rgba + pixel_offset( x, y, side );

				if( filled > 0.0f )
					blend_colour( pixel, blue, filled );
				if( outline > 0.0f )
					blend_colour( pixel, orange, outline );
			}
		}
	}

	void rasterize( const rect_list_t& rects, std::int32_t side, std::uint8_t* rgba ) noexcept {
		if( !rgba || side <= 0 )
			return;

		for( std::size_t index = 0; index < rects.m_count; ++index )
			fill_rect( rects.m_rects[ index ], side, rgba );
	}
}
