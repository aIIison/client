#include "ui_image.h"

#include <algorithm>

namespace p2sr {
	namespace {
		// the mean of the pixels up to radius places before and after this one, along its row or down its column. past
		// the picture's edge its last pixel counts again.
		void write_line_mean( const image_t& picture, std::int32_t x, std::int32_t y, std::int32_t radius, bool down,
		                      std::uint8_t* target ) noexcept {
			std::int32_t sums[ 4 ]{ };

			for( std::int32_t offset = -radius; offset <= radius; ++offset ) {
				const std::int32_t column = std::clamp( down ? x : x + offset, 0, picture.m_width - 1 );
				const std::int32_t row    = std::clamp( down ? y + offset : y, 0, picture.m_height - 1 );
				const auto         pixel  = static_cast< std::size_t >( row * picture.m_width + column );

				for( std::size_t channel = 0; channel < 4; ++channel )
					sums[ channel ] += picture.m_pixels[ pixel * 4 + channel ];
			}

			const std::int32_t count = radius * 2 + 1;

			for( std::size_t channel = 0; channel < 4; ++channel )
				target[ channel ] = static_cast< std::uint8_t >( ( sums[ channel ] + radius ) / count );
		}

		void blur_lines( const image_t& picture, std::int32_t radius, bool down, image_t& softer ) {
			std::uint8_t* target = softer.m_pixels.data( );

			for( std::int32_t y = 0; y < picture.m_height; ++y ) {
				for( std::int32_t x = 0; x < picture.m_width; ++x, target += 4 )
					write_line_mean( picture, x, y, radius, down, target );
			}
		}
	}

	image_t blurred( image_t picture, std::int32_t radius ) {
		image_t softer = picture;

		for( int pass = 0; pass < 3; ++pass ) {
			blur_lines( picture, radius, false, softer );
			blur_lines( softer, radius, true, picture );
		}

		return picture;
	}
}
