#include "rank_colour.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace p2sr {
	namespace {
		// a colour of the scale and the place that has it; the places between two get a mix of both.
		struct scale_stop_t {
			std::int32_t m_rank;
			rgba_t       m_colour;
		};

		constexpr scale_stop_t scale[]{
		    { 0, { 0x94, 0x00, 0xD3 } },
		    { 10, { 0x00, 0x00, 0xFF } },
		    { 20, { 0x00, 0x64, 0x00 } },
		    { 50, { 0xD6, 0x71, 0x04 } },
		    { 500, { 0x8B, 0x00, 0x00 } },
		};

		constexpr rgba_t first_place{ 0xD9, 0x80, 0xFF };
		constexpr rgba_t beyond_scale{ 0x88, 0x88, 0x88 };

		// how much of the way to white a colour goes, to be read on a dark background.
		constexpr float lift{ 0.45f };

		// a colour by how light it looks (0 black, 1 white), and by its green to red and blue to yellow: oklab.
		struct oklab_t {
			float m_lightness;
			float m_green_red;
			float m_blue_yellow;
		};

		std::uint8_t mix( std::uint8_t from, std::uint8_t to, float share ) noexcept {
			return static_cast< std::uint8_t >( std::lround( from + ( to - from ) * share ) );
		}

		// a channel as an amount of light, and back.
		float light( std::uint8_t channel ) noexcept {
			const float value = channel / 255.0f;
			return value <= 0.04045f ? value / 12.92f : std::pow( ( value + 0.055f ) / 1.055f, 2.4f );
		}

		std::uint8_t channel( float light ) noexcept {
			const float value = light <= 0.0031308f ? 12.92f * light : 1.055f * std::pow( light, 1.0f / 2.4f ) - 0.055f;
			return static_cast< std::uint8_t >( std::lround( 255.0f * std::clamp( value, 0.0f, 1.0f ) ) );
		}

		// the published conversions between linear RGB and oklab.
		oklab_t to_oklab( const rgba_t& colour ) noexcept {
			const float red   = light( colour.m_r );
			const float green = light( colour.m_g );
			const float blue  = light( colour.m_b );

			// what the eye's three kinds of cones see.
			const float l = std::cbrt( 0.4122214708f * red + 0.5363325363f * green + 0.0514459929f * blue );
			const float m = std::cbrt( 0.2119034982f * red + 0.6806995451f * green + 0.1073969566f * blue );
			const float s = std::cbrt( 0.0883024619f * red + 0.2817188376f * green + 0.6299787005f * blue );

			oklab_t lab{ };
			lab.m_lightness   = 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s;
			lab.m_green_red   = 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s;
			lab.m_blue_yellow = 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s;

			return lab;
		}

		rgba_t from_oklab( const oklab_t& lab ) noexcept {
			const float l = lab.m_lightness + 0.3963377774f * lab.m_green_red + 0.2158037573f * lab.m_blue_yellow;
			const float m = lab.m_lightness - 0.1055613458f * lab.m_green_red - 0.0638541728f * lab.m_blue_yellow;
			const float s = lab.m_lightness - 0.0894841775f * lab.m_green_red - 1.2914855480f * lab.m_blue_yellow;

			// the cones' light, then red, green and blue.
			const float l3 = l * l * l;
			const float m3 = m * m * m;
			const float s3 = s * s * s;

			rgba_t colour{ };
			colour.m_r = channel( 4.0767416621f * l3 - 3.3077115913f * m3 + 0.2309699292f * s3 );
			colour.m_g = channel( -1.2684380046f * l3 + 2.6097574011f * m3 - 0.3413193965f * s3 );
			colour.m_b = channel( -0.0041960863f * l3 - 0.7034186147f * m3 + 1.7076147010f * s3 );

			return colour;
		}

		rgba_t scale_colour( std::int32_t rank ) noexcept {
			// the two stops the place is between.
			const scale_stop_t* to = std::begin( scale ) + 1;
			while( to->m_rank < rank )
				++to;

			const scale_stop_t* from  = to - 1;
			const float         share = static_cast< float >( rank - from->m_rank ) / ( to->m_rank - from->m_rank );

			rgba_t colour{ };
			colour.m_r = mix( from->m_colour.m_r, to->m_colour.m_r, share );
			colour.m_g = mix( from->m_colour.m_g, to->m_colour.m_g, share );
			colour.m_b = mix( from->m_colour.m_b, to->m_colour.m_b, share );

			return colour;
		}
	}

	rgba_t rank_colour( std::int32_t rank, bool on_white ) noexcept {
		const bool   on_scale = rank <= std::end( scale )[ -1 ].m_rank;
		const rgba_t colour   = on_scale ? scale_colour( rank ) : beyond_scale;

		if( on_white )
			return colour;

		if( rank <= 1 )
			return first_place;

		oklab_t lab = to_oklab( colour );

		// white is light without a hue.
		lab.m_lightness += ( 1.0f - lab.m_lightness ) * lift;
		lab.m_green_red *= 1.0f - lift;
		lab.m_blue_yellow *= 1.0f - lift;

		return from_oklab( lab );
	}
}
