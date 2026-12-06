#include "crosshair_shapes.h"

#include <algorithm>
#include <cmath>

namespace p2sr::crosshair {
	namespace {
		// the quickhud's sizes at scale 1, in pixels.
		constexpr std::int32_t quickhud_reach{ 16 };     // from the centre pixel to a side
		constexpr std::int32_t quickhud_height{ 20 };    // a bracket's or bar's height
		constexpr std::int32_t quickhud_thickness{ 2 };  // a bracket's lines
		constexpr std::int32_t quickhud_tick{ 5 };       // a bracket's top and bottom
		constexpr std::int32_t quickhud_bar{ 4 };        // a bar's width
		constexpr std::int32_t quickhud_square{ 6 };     // a square's side
		constexpr std::int32_t quickhud_border{ 1 };     // an outline's width

		// the keys of each part, apart for each side, the crosshair and the quickhud.
		constexpr std::uint32_t crosshair_key{ 1 };
		constexpr std::uint32_t outline_key{ 16 };
		constexpr std::uint32_t quickhud_key{ 100 };
		constexpr std::uint32_t side_keys{ 20 };

		std::uint32_t alpha_of( std::uint32_t colour ) noexcept {
			return colour >> 24;
		}

		void add_rect( rect_list_t& out, std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height, std::uint32_t colour, std::uint32_t key ) noexcept {
			if( width > 0 && height > 0 )
				out.add( { static_cast< float >( x ), static_cast< float >( y ), static_cast< float >( width ), static_cast< float >( height ), colour, key } );
		}

		// a box's outline as four rects that don't overlap, so a colour
		// with alpha is even all round.
		void add_frame( rect_list_t& out, std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height, std::int32_t border, std::uint32_t colour,
		                std::uint32_t key ) noexcept {
			border = std::min( { border, width / 2, height / 2 } );
			if( border <= 0 ) {
				add_rect( out, x, y, width, height, colour, key );
				return;
			}
			add_rect( out, x, y, width, border, colour, key );
			add_rect( out, x, y + height - border, width, border, colour, key + 1 );
			add_rect( out, x, y + border, border, height - 2 * border, colour, key + 2 );
			add_rect( out, x + width - border, y + border, border, height - 2 * border, colour, key + 3 );
		}
	}

	bool rect_list_t::add( const rect_t& rect ) noexcept {
		if( m_count >= m_rects.size( ) )
			return false;
		m_rects[ m_count++ ] = rect;
		return true;
	}

	std::int32_t scaled_pixels( std::int32_t value, float scale, std::int32_t minimum ) noexcept {
		if( value <= 0 )
			return 0;
		const auto pixels = static_cast< std::int32_t >( std::lround( static_cast< float >( value ) * scale ) );
		return std::max( pixels, minimum );
	}

	void crosshair_rects( const crosshair_options_t& options, float scale, rect_list_t& out ) noexcept {
		out.m_count = 0;

		const std::int32_t size      = scaled_pixels( options.m_size, scale );
		const std::int32_t gap       = scaled_pixels( options.m_gap, scale, 0 );
		const std::int32_t thickness = std::max( scaled_pixels( options.m_thickness, scale ), 1 );
		const std::int32_t outline   = scaled_pixels( options.m_outline, scale );

		// the centre block, thickness wide, on the centre pixel; the arms
		// keep gap pixels from it on every side.
		const std::int32_t near = -( thickness / 2 );
		const std::int32_t far  = near + thickness;

		struct part_t {
			std::int32_t m_x, m_y, m_width, m_height;
			bool         m_shown;
		};
		const bool   arms = options.m_style != crosshair_style_t::dot && size > 0;
		const part_t parts[]{
		    { near - gap - size, near, size, thickness, arms },                                                   // left
		    { far + gap, near, size, thickness, arms },                                                           // right
		    { near, near - gap - size, thickness, size, arms && options.m_style != crosshair_style_t::t_shape },  // top
		    { near, far + gap, thickness, size, arms },                                                           // bottom
		    { near, near, thickness, thickness, options.m_centre_dot || options.m_style == crosshair_style_t::dot },
		};

		// black, as opaque as the crosshair.
		const std::uint32_t edge = options.m_colour & 0xFF000000u;
		if( outline > 0 && alpha_of( options.m_colour ) != 0 ) {
			for( std::uint32_t index = 0; index < std::size( parts ); ++index ) {
				const part_t& part = parts[ index ];
				if( part.m_shown )
					add_rect( out, part.m_x - outline, part.m_y - outline, part.m_width + 2 * outline, part.m_height + 2 * outline, edge, outline_key + index );
			}
		}
		for( std::uint32_t index = 0; index < std::size( parts ); ++index ) {
			const part_t& part = parts[ index ];
			if( part.m_shown )
				add_rect( out, part.m_x, part.m_y, part.m_width, part.m_height, options.m_colour, crosshair_key + index );
		}
	}

	void quickhud_rects( const quickhud_options_t& options, const quickhud_state_t& state, float scale, rect_list_t& out ) noexcept {
		out.m_count = 0;
		if( !state.m_held )
			return;

		const std::int32_t reach     = scaled_pixels( quickhud_reach, scale );
		const std::int32_t height    = scaled_pixels( quickhud_height, scale );
		const std::int32_t thickness = scaled_pixels( quickhud_thickness, scale );
		const std::int32_t tick      = scaled_pixels( quickhud_tick, scale );
		const std::int32_t bar       = scaled_pixels( quickhud_bar, scale );
		const std::int32_t square    = scaled_pixels( quickhud_square, scale );
		const std::int32_t border    = scaled_pixels( quickhud_border, scale );
		const std::int32_t top       = -( height / 2 );

		for( int side = 0; side < 2; ++side ) {
			if( !state.m_can_fire[ side ] )
				continue;

			const bool          placed = state.m_placed[ side ];
			const bool          left   = side == 0;
			const std::uint32_t colour = left ? options.m_blue : options.m_orange;
			const std::uint32_t key    = quickhud_key + static_cast< std::uint32_t >( side ) * side_keys;
			// a side's shape, width wide, from the centre pixel's side out:
			// its left edge.
			const auto from = [ & ]( std::int32_t width ) {
				return left ? -reach - width : reach + 1;
			};

			switch( options.m_style ) {
			case quickhud_style_t::brackets: {
				const std::uint32_t shown = placed ? colour : with_alpha( colour, static_cast< std::int32_t >( alpha_of( colour ) / 3 ) );
				const std::int32_t  x     = from( thickness );
				// the ticks point in, toward the centre.
				const std::int32_t tick_x = left ? x : x + thickness - tick;
				add_rect( out, x, top, thickness, height, shown, key );
				add_rect( out, tick_x, top, tick, thickness, shown, key + 1 );
				add_rect( out, tick_x, top + height - thickness, tick, thickness, shown, key + 2 );
				break;
			}
			case quickhud_style_t::bars:
				if( placed )
					add_rect( out, from( bar ), top, bar, height, colour, key + 4 );
				else
					add_frame( out, from( bar ), top, bar, height, border, colour, key + 8 );
				break;
			case quickhud_style_t::squares:
				if( placed )
					add_rect( out, from( square ), -( square / 2 ), square, square, colour, key + 4 );
				else
					add_frame( out, from( square ), -( square / 2 ), square, square, border, colour, key + 8 );
				break;
			}
		}
	}

	bool parse_colour( const char* text, std::uint32_t& out ) noexcept {
		if( !text )
			return false;
		if( text[ 0 ] == '#' )
			++text;

		std::uint32_t value = 0;
		for( int index = 0; index < 6; ++index ) {
			const char    character = text[ index ];
			std::uint32_t digit{ };
			if( character >= '0' && character <= '9' )
				digit = static_cast< std::uint32_t >( character - '0' );
			else if( character >= 'a' && character <= 'f' )
				digit = static_cast< std::uint32_t >( character - 'a' + 10 );
			else if( character >= 'A' && character <= 'F' )
				digit = static_cast< std::uint32_t >( character - 'A' + 10 );
			else
				return false;
			value = value << 4 | digit;
		}
		if( text[ 6 ] != '\0' )
			return false;

		out = 0xFF000000u | value;
		return true;
	}

	std::uint32_t with_alpha( std::uint32_t colour, std::int32_t alpha ) noexcept {
		const auto clamped = static_cast< std::uint32_t >( std::clamp( alpha, 0, 255 ) );
		return ( colour & 0x00FFFFFFu ) | clamped << 24;
	}

	void rasterize( const rect_list_t& rects, std::int32_t side, std::uint8_t* rgba ) noexcept {
		if( !rgba || side <= 0 )
			return;

		const std::int32_t centre = side / 2;
		for( std::size_t index = 0; index < rects.m_count; ++index ) {
			const rect_t&      rect   = rects.m_rects[ index ];
			const std::int32_t left   = std::max( static_cast< std::int32_t >( std::floor( rect.m_x ) ) + centre, 0 );
			const std::int32_t top    = std::max( static_cast< std::int32_t >( std::floor( rect.m_y ) ) + centre, 0 );
			const std::int32_t right  = std::min( static_cast< std::int32_t >( std::floor( rect.m_x + rect.m_width ) ) + centre, side );
			const std::int32_t bottom = std::min( static_cast< std::int32_t >( std::floor( rect.m_y + rect.m_height ) ) + centre, side );

			const float source_alpha = static_cast< float >( alpha_of( rect.m_colour ) ) / 255.0f;
			const float source[ 3 ]{ static_cast< float >( rect.m_colour >> 16 & 0xFF ), static_cast< float >( rect.m_colour >> 8 & 0xFF ),
			                         static_cast< float >( rect.m_colour & 0xFF ) };
			for( std::int32_t y = top; y < bottom; ++y ) {
				for( std::int32_t x = left; x < right; ++x ) {
					std::uint8_t* pixel      = rgba + ( static_cast< std::size_t >( y ) * static_cast< std::size_t >( side ) + static_cast< std::size_t >( x ) ) * 4;
					const float   dest_alpha = static_cast< float >( pixel[ 3 ] ) / 255.0f;
					const float   alpha      = source_alpha + dest_alpha * ( 1.0f - source_alpha );
					if( alpha <= 0.0f )
						continue;
					for( int channel = 0; channel < 3; ++channel ) {
						const float value = ( source[ channel ] * source_alpha + static_cast< float >( pixel[ channel ] ) * dest_alpha * ( 1.0f - source_alpha ) ) / alpha;
						pixel[ channel ]  = static_cast< std::uint8_t >( std::lround( std::clamp( value, 0.0f, 255.0f ) ) );
					}
					pixel[ 3 ] = static_cast< std::uint8_t >( std::lround( alpha * 255.0f ) );
				}
			}
		}
	}
}
