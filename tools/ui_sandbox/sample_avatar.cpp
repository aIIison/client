#include "sample_avatar.h"

#include <algorithm>

namespace p2sr::sandbox {
	void draw_sample_avatar( std::uint64_t id, avatar_t& out ) {
		constexpr std::int32_t side  = 32;
		const std::uint32_t    seed  = static_cast< std::uint32_t >( id * 2654435761u );
		const int              red   = 60 + static_cast< int >( seed % 140 );
		const int              green = 60 + static_cast< int >( ( seed >> 8 ) % 140 );
		const int              blue  = 60 + static_cast< int >( ( seed >> 16 ) % 140 );
		out.m_width                  = side;
		out.m_height                 = side;
		for( std::int32_t y = 0; y < side; ++y ) {
			for( std::int32_t x = 0; x < side; ++x ) {
				const std::int32_t head   = ( x - 16 ) * ( x - 16 ) + ( y - 12 ) * ( y - 12 );
				const std::int32_t body   = ( x - 16 ) * ( x - 16 ) + ( y - 34 ) * ( y - 34 );
				const bool         figure = head < 36 || body < 144;
				std::uint8_t*      pixel  = out.m_rgba + ( y * side + x ) * 4;
				const int          shade  = figure ? 70 : -( y / 2 );
				pixel[ 0 ]                = static_cast< std::uint8_t >( std::clamp( red + shade, 0, 255 ) );
				pixel[ 1 ]                = static_cast< std::uint8_t >( std::clamp( green + shade, 0, 255 ) );
				pixel[ 2 ]                = static_cast< std::uint8_t >( std::clamp( blue + shade, 0, 255 ) );
				pixel[ 3 ]                = 255;
			}
		}
	}
}
