#include "colour.h"

#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

// reading and writing colours as text, and turning them into hue, saturation and value and back.

namespace p2sr {
	namespace {
		std::uint8_t channel_of( float value ) noexcept {
			return static_cast< std::uint8_t >( std::lround( std::clamp( value, 0.0f, 1.0f ) * 255.0f ) );
		}

		// one channel of a hex colour's digits. the short forms double each digit: #F80 is #FF8800.
		std::uint8_t channel_at( const int* digits, std::size_t index, bool short_form ) noexcept {
			if( short_form )
				return static_cast< std::uint8_t >( digits[ index ] * 17 );

			return static_cast< std::uint8_t >( digits[ index * 2 ] * 16 + digits[ index * 2 + 1 ] );
		}
	}

	std::uint32_t with_alpha( std::uint32_t colour, std::int32_t alpha ) noexcept {
		const auto clamped = static_cast< std::uint32_t >( std::clamp( alpha, 0, 255 ) );
		return ( colour & 0x00FFFFFFu ) | clamped << 24;
	}

	bool parse_hex_colour( const char* text, rgba_t& out, colour_format_t* format ) noexcept {
		if( !text )
			return false;

		// blanks and a '#' may come first.
		while( blank( *text ) )
			++text;

		if( *text == '#' )
			++text;

		// the digits, at most eight.
		int         digits[ 8 ]{ };
		std::size_t count = 0;

		for( ; hex_value( *text ) >= 0; ++text ) {
			if( count == 8 )
				return false;

			digits[ count++ ] = hex_value( *text );
		}

		// only blanks may follow, and the number of digits has to be one of the forms.
		while( blank( *text ) )
			++text;

		const bool known_form = count == 3 || count == 4 || count == 6 || count == 8;
		if( *text != '\0' || !known_form )
			return false;

		// the alpha is opaque unless it was written.
		const bool short_form = count < 6;
		const bool alpha      = count == 4 || count == 8;

		out.m_r = channel_at( digits, 0, short_form );
		out.m_g = channel_at( digits, 1, short_form );
		out.m_b = channel_at( digits, 2, short_form );
		out.m_a = alpha ? channel_at( digits, 3, short_form ) : std::uint8_t{ 255 };

		if( format )
			*format = alpha ? colour_format_t::rgba : colour_format_t::rgb;

		return true;
	}

	colour_format_t hex_format( const char* text ) noexcept {
		rgba_t          colour{ };
		colour_format_t format{ colour_format_t::none };

		return parse_hex_colour( text, colour, &format ) ? format : colour_format_t::none;
	}

	void format_hex_colour( const rgba_t& colour, colour_format_t format, char* out, std::size_t size ) noexcept {
		if( !out || size == 0 )
			return;

		if( format == colour_format_t::rgba )
			std::snprintf( out, size, "#%02X%02X%02X%02X", colour.m_r, colour.m_g, colour.m_b, colour.m_a );
		else if( format == colour_format_t::rgb )
			std::snprintf( out, size, "#%02X%02X%02X", colour.m_r, colour.m_g, colour.m_b );
		else
			out[ 0 ] = '\0';
	}

	bool parse_channel( const char* text, std::uint8_t& out ) noexcept {
		if( !text )
			return false;

		while( blank( *text ) )
			++text;

		// at most three digits.
		int         value  = 0;
		std::size_t digits = 0;

		for( ; decimal_digit( *text ); ++text ) {
			value = value * 10 + ( *text - '0' );

			if( ++digits > 3 )
				return false;
		}

		// only blanks may follow.
		while( blank( *text ) )
			++text;

		if( digits == 0 || *text != '\0' || value > 255 )
			return false;

		out = static_cast< std::uint8_t >( value );
		return true;
	}

	hsv_t to_hsv( const rgba_t& colour ) noexcept {
		// how bright the brightest channel is, and how far the darkest is below it.
		const float r       = colour.m_r / 255.0f;
		const float g       = colour.m_g / 255.0f;
		const float b       = colour.m_b / 255.0f;
		const float maximum = std::max( { r, g, b } );
		const float delta   = maximum - std::min( { r, g, b } );

		hsv_t hsv{ };
		hsv.m_s = maximum > 0.0f ? delta / maximum : 0.0f;
		hsv.m_v = maximum;

		// a grey has no hue.
		if( delta <= 0.0f )
			return hsv;

		// the brightest channel says which third of the wheel the hue is in, the other two where in it.
		if( maximum == r )
			hsv.m_h = 60.0f * ( ( g - b ) / delta );
		else if( maximum == g )
			hsv.m_h = 60.0f * ( ( b - r ) / delta + 2.0f );
		else
			hsv.m_h = 60.0f * ( ( r - g ) / delta + 4.0f );

		if( hsv.m_h < 0.0f )
			hsv.m_h += 360.0f;

		return hsv;
	}

	rgba_t from_hsv( const hsv_t& hsv, std::uint8_t alpha ) noexcept {
		// one turn of the wheel: 0 to 360.
		float hue = std::fmod( hsv.m_h, 360.0f );
		if( !std::isfinite( hue ) )
			hue = 0.0f;
		else if( hue < 0.0f )
			hue += 360.0f;

		const float saturation = std::clamp( hsv.m_s, 0.0f, 1.0f );
		const float value      = std::clamp( hsv.m_v, 0.0f, 1.0f );

		// the chroma along the hue's sixth of the wheel, lifted by the value.
		const float chroma = value * saturation;
		const float sixth  = hue / 60.0f;
		const float second = chroma * ( 1.0f - std::fabs( std::fmod( sixth, 2.0f ) - 1.0f ) );
		const float lift   = value - chroma;

		// the hue's sixth says which channel gets most and which one is second; the third stays 0.
		float r{ };
		float g{ };
		float b{ };

		switch( static_cast< int >( sixth ) % 6 ) {
		case 0:
			r = chroma;
			g = second;
			break;
		case 1:
			r = second;
			g = chroma;
			break;
		case 2:
			g = chroma;
			b = second;
			break;
		case 3:
			g = second;
			b = chroma;
			break;
		case 4:
			r = second;
			b = chroma;
			break;
		default:
			r = chroma;
			b = second;
			break;
		}

		return { channel_of( r + lift ), channel_of( g + lift ), channel_of( b + lift ), alpha };
	}
}
