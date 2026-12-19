#include "crosshair_shapes.h"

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

		void add_rect( rect_list_t& out, float x, float y, float width, float height, std::uint32_t colour, std::uint32_t key ) noexcept {
			if( width > 0.0f && height > 0.0f )
				out.add( { x, y, width, height, colour, key } );
		}

		// half a length: whole pixels, rounded down, with Point scaling.
		float half( float length, scaling_t scaling ) noexcept {
			return scaling == scaling_t::point ? std::floor( length * 0.5f ) : length * 0.5f;
		}

		// a box's outline as four rects that don't overlap, so a colour
		// with alpha is even all round.
		void add_frame( rect_list_t& out, float x, float y, float width, float height, float border, scaling_t scaling, std::uint32_t colour, std::uint32_t key ) noexcept {
			border = std::min( { border, half( width, scaling ), half( height, scaling ) } );
			if( border <= 0.0f ) {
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

	std::int32_t scaled_pixels( float value, float scale, std::int32_t minimum ) noexcept {
		if( !( value > 0.0f ) )
			return 0;
		const auto pixels = static_cast< std::int32_t >( std::lround( value * scale ) );
		return std::max( pixels, minimum );
	}

	float scaled_length( float value, float scale, scaling_t scaling, std::int32_t minimum ) noexcept {
		if( !( value > 0.0f ) || !( scale > 0.0f ) )
			return 0.0f;
		return scaling == scaling_t::point ? static_cast< float >( scaled_pixels( value, scale, minimum ) ) : value * scale;
	}

	void crosshair_rects( const crosshair_options_t& options, float scale, rect_list_t& out ) noexcept {
		out.m_count = 0;

		const scaling_t scaling   = options.m_scaling;
		const float     size      = scaled_length( options.m_size, scale, scaling );
		const float     gap       = scaled_length( options.m_gap, scale, scaling, 0 );
		const float     thickness = scaling == scaling_t::point ? std::max( scaled_length( options.m_thickness, scale, scaling ), 1.0f ) : scaled_length( options.m_thickness, scale, scaling );
		const float     outline   = scaled_length( options.m_outline, scale, scaling );
		if( !( thickness > 0.0f ) )
			return;

		// the centre block, thickness wide, on the centre pixel: round its
		// middle when the thickness rounded up is odd, round its top-left
		// corner when even, so whole sizes stay on whole pixels and a
		// fraction below one stays inside the centre pixel; the arms keep
		// gap pixels from it on every side.
		const float middle = static_cast< std::int32_t >( std::ceil( thickness ) ) % 2 == 1 ? 0.5f : 0.0f;
		const float near   = middle - thickness * 0.5f;
		const float far    = near + thickness;

		struct part_t {
			float m_x, m_y, m_width, m_height;
			bool  m_shown;
		};
		const bool   arms = options.m_style != crosshair_style_t::dot && size > 0.0f;
		const part_t parts[]{
		    { near - gap - size, near, size, thickness, arms },                                                   // left
		    { far + gap, near, size, thickness, arms },                                                           // right
		    { near, near - gap - size, thickness, size, arms && options.m_style != crosshair_style_t::t_shape },  // top
		    { near, far + gap, thickness, size, arms },                                                           // bottom
		    { near, near, thickness, thickness, options.m_centre_dot || options.m_style == crosshair_style_t::dot },
		};

		// black, as opaque as the crosshair.
		const std::uint32_t edge = options.m_colour & 0xFF000000u;
		if( outline > 0.0f && alpha_of( options.m_colour ) != 0 ) {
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
		if( options.m_hidden || !state.m_held )
			return;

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

			const bool          placed = state.m_placed[ side ];
			const bool          left   = side == 0;
			const std::uint32_t colour = left ? options.m_blue : options.m_orange;
			const std::uint32_t key    = quickhud_key + static_cast< std::uint32_t >( side ) * side_keys;
			// a side's shape, width wide, from the centre pixel's side out:
			// its left edge.
			const auto from = [ & ]( float width ) {
				return left ? -reach - width : reach + 1.0f;
			};

			switch( options.m_style ) {
			case quickhud_style_t::brackets: {
				const std::uint32_t shown = placed ? colour : with_alpha( colour, static_cast< std::int32_t >( alpha_of( colour ) / 3 ) );
				const float         x     = from( thickness );
				// the ticks point in, toward the centre.
				const float tick_x = left ? x : x + thickness - tick;
				add_rect( out, x, top, thickness, height, shown, key );
				add_rect( out, tick_x, top, tick, thickness, shown, key + 1 );
				add_rect( out, tick_x, top + height - thickness, tick, thickness, shown, key + 2 );
				break;
			}
			case quickhud_style_t::bars:
				if( placed )
					add_rect( out, from( bar ), top, bar, height, colour, key + 4 );
				else
					add_frame( out, from( bar ), top, bar, height, border, scaling, colour, key + 8 );
				break;
			case quickhud_style_t::squares:
				if( placed )
					add_rect( out, from( square ), -half( square, scaling ), square, square, colour, key + 4 );
				else
					add_frame( out, from( square ), -half( square, scaling ), square, square, border, scaling, colour, key + 8 );
				break;
			}
		}
	}

	bool parse_colour( const char* text, std::uint32_t& out ) noexcept {
		if( !text )
			return false;
		if( text[ 0 ] == '#' )
			++text;

		std::uint32_t value  = 0;
		int           digits = 0;
		for( ; digits < 8 && text[ digits ] != '\0'; ++digits ) {
			const int     index     = digits;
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
		if( text[ digits ] != '\0' || ( digits != 6 && digits != 8 ) )
			return false;

		// RRGGBBAA: the alpha moves to the top.
		out = digits == 6 ? 0xFF000000u | value : ( value >> 8 ) | ( value << 24 );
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
			const rect_t&      rect = rects.m_rects[ index ];
			const float        x0 = rect.m_x + static_cast< float >( centre ), y0 = rect.m_y + static_cast< float >( centre );
			const float        x1 = x0 + rect.m_width, y1 = y0 + rect.m_height;
			const std::int32_t left   = std::max( static_cast< std::int32_t >( std::floor( x0 ) ), 0 );
			const std::int32_t top    = std::max( static_cast< std::int32_t >( std::floor( y0 ) ), 0 );
			const std::int32_t right  = std::min( static_cast< std::int32_t >( std::ceil( x1 ) ), side );
			const std::int32_t bottom = std::min( static_cast< std::int32_t >( std::ceil( y1 ) ), side );
			// how much of the pixel at a whole coordinate the rect covers along one axis.
			const auto covered = []( std::int32_t at, float from, float to ) {
				return std::max( std::min( static_cast< float >( at + 1 ), to ) - std::max( static_cast< float >( at ), from ), 0.0f );
			};

			const float rect_alpha = static_cast< float >( alpha_of( rect.m_colour ) ) / 255.0f;
			const float source[ 3 ]{ static_cast< float >( rect.m_colour >> 16 & 0xFF ), static_cast< float >( rect.m_colour >> 8 & 0xFF ),
			                         static_cast< float >( rect.m_colour & 0xFF ) };
			for( std::int32_t y = top; y < bottom; ++y ) {
				for( std::int32_t x = left; x < right; ++x ) {
					const float source_alpha = rect_alpha * covered( x, x0, x1 ) * covered( y, y0, y1 );
					if( source_alpha <= 0.0f )
						continue;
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
