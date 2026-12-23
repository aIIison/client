#include "colour.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace p2sr {
	namespace {
		bool blank( char character ) noexcept {
			return character == ' ' || character == '\t' || character == '\r' || character == '\n';
		}

		int hex_digit( char character ) noexcept {
			if( character >= '0' && character <= '9' )
				return character - '0';

			if( character >= 'a' && character <= 'f' )
				return character - 'a' + 10;

			if( character >= 'A' && character <= 'F' )
				return character - 'A' + 10;

			return -1;
		}

		std::uint8_t channel_of( float value ) noexcept {
			return static_cast< std::uint8_t >( std::lround( std::clamp( value, 0.0f, 1.0f ) * 255.0f ) );
		}
	}

	bool parse_hex_colour( const char* text, rgba_t& out, colour_format_t* format ) noexcept {
		if( !text )
			return false;

		while( blank( *text ) )
			++text;

		if( *text == '#' )
			++text;

		int         digits[ 8 ]{ };
		std::size_t count = 0;

		for( ; hex_digit( *text ) >= 0; ++text ) {
			if( count == 8 )
				return false;

			digits[ count++ ] = hex_digit( *text );
		}
		while( blank( *text ) )
			++text;

		if( *text != '\0' || ( count != 3 && count != 4 && count != 6 && count != 8 ) )
			return false;

		// the short forms double each digit: #F80 is #FF8800.
		const bool short_form = count < 6;
		const auto channel    = [ & ]( std::size_t index ) {
            return static_cast< std::uint8_t >( short_form ? digits[ index ] * 17
			                                                  : digits[ index * 2 ] * 16 + digits[ index * 2 + 1 ] );
		};

		const bool alpha = count == 4 || count == 8;
		out              = { channel( 0 ), channel( 1 ), channel( 2 ), alpha ? channel( 3 ) : std::uint8_t{ 255 } };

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

		int         value  = 0;
		std::size_t digits = 0;

		for( ; *text >= '0' && *text <= '9'; ++text ) {
			value = value * 10 + ( *text - '0' );

			if( ++digits > 3 )
				return false;
		}
		while( blank( *text ) )
			++text;

		if( digits == 0 || *text != '\0' || value > 255 )
			return false;

		out = static_cast< std::uint8_t >( value );
		return true;
	}

	hsv_t to_hsv( const rgba_t& colour ) noexcept {
		const float r       = colour.m_r / 255.0f;
		const float g       = colour.m_g / 255.0f;
		const float b       = colour.m_b / 255.0f;
		const float maximum = std::max( { r, g, b } );
		const float delta   = maximum - std::min( { r, g, b } );

		hsv_t hsv{ 0.0f, maximum > 0.0f ? delta / maximum : 0.0f, maximum };

		if( delta <= 0.0f )
			return hsv;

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
		float hue = std::fmod( hsv.m_h, 360.0f );
		if( hue < 0.0f || !std::isfinite( hue ) )
			hue = std::isfinite( hue ) ? hue + 360.0f : 0.0f;

		const float saturation = std::clamp( hsv.m_s, 0.0f, 1.0f );
		const float value      = std::clamp( hsv.m_v, 0.0f, 1.0f );

		// the chroma along the hue's sixth of the wheel, lifted by the value.
		const float chroma = value * saturation;
		const float sixth  = hue / 60.0f;
		const float second = chroma * ( 1.0f - std::fabs( std::fmod( sixth, 2.0f ) - 1.0f ) );
		const float lift   = value - chroma;

		float r{ }, g{ }, b{ };

		switch( static_cast< int >( sixth ) % 6 ) {
		case 0:
			r = chroma, g = second;
			break;
		case 1:
			r = second, g = chroma;
			break;
		case 2:
			g = chroma, b = second;
			break;
		case 3:
			g = second, b = chroma;
			break;
		case 4:
			r = second, b = chroma;
			break;
		default:
			r = chroma, b = second;
			break;
		}

		return { channel_of( r + lift ), channel_of( g + lift ), channel_of( b + lift ), alpha };
	}
}
