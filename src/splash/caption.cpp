#include "caption.h"

#include "letters.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace p2sr::splash {
	namespace {
		// where its middle is, as a share of the window's height. it is in the middle of the width.
		constexpr float caption_height{ 0.925f };

		// the letters are this share of the window's height, but never too small to read.
		constexpr float        letter_share{ 1.0f / 54.0f };
		constexpr std::int32_t least_letters{ 13 };

		// what the theme calls Text, and how dark the shadow around it is.
		constexpr std::uint8_t text_colour[]{ 0xEC, 0xED, 0xEF };
		constexpr float        shadow_strength{ 0.6f };

		// it comes just after the film has faded in, or a moment after it was said, and goes as the lights gather for the
		// logo. in seconds.
		constexpr float comes_at{ 0.3f };
		constexpr float comes_for{ 0.7f };
		constexpr float goes_for{ 0.4f };

		// a breath takes as long as a calm person's, and never quite takes the text away.
		constexpr float breath_seconds{ 3.0f };
		constexpr float breathed_out{ 0.45f };
		constexpr float breathed_in{ 0.85f };

		constexpr float full_turn{ 6.2831853f };

		// the letters over their shadow, which is what was a black picture of them.
		void lay_over( const image_t& letters, image_t& shadow ) {
			for( std::size_t pixel = 0; pixel < shadow.m_pixels.size( ); pixel += 4 ) {
				const float letter = static_cast< float >( letters.m_pixels[ pixel + 3 ] ) / 255.0f;
				const float dark   = static_cast< float >( shadow.m_pixels[ pixel + 3 ] ) * shadow_strength;

				for( std::size_t channel = 0; channel < 3; ++channel )
					shadow.m_pixels[ pixel + channel ] =
					    static_cast< std::uint8_t >( std::lround( letter * text_colour[ channel ] ) );

				shadow.m_pixels[ pixel + 3 ] =
				    static_cast< std::uint8_t >( std::lround( letter * 255.0f + ( 1.0f - letter ) * dark ) );
			}
		}
	}

	layer_t draw_caption( const std::string& fonts, const std::string& text, std::int32_t width, std::int32_t height ) {
		const auto         share = static_cast< std::int32_t >( std::lround( height * letter_share ) );
		const std::int32_t size  = std::max( least_letters, share );

		Font font{ fonts + "/BarlowCondensed-Medium.ttf", size };
		if( !font.opened( ) )
			return { };

		// the shadow needs as much room around the line as a letter.
		image_t letters{ };
		letters.m_width  = static_cast< std::int32_t >( std::ceil( font.width( text ) ) ) + size * 2;
		letters.m_height = size * 3;
		letters.m_pixels.resize( static_cast< std::size_t >( letters.m_width * letters.m_height ) * 4 );

		font.write( text, static_cast< float >( size ), size * 2 - size / 7, letters );

		layer_t caption{ };
		caption.m_image = blurred( letters, std::max( 1, size / 7 ) );
		lay_over( letters, caption.m_image );

		// on whole pixels, so that it stays sharp.
		const float middle = static_cast< float >( height ) * caption_height;
		caption.m_left     = ( width - letters.m_width ) / 2;
		caption.m_top      = static_cast< std::int32_t >( std::lround( middle - static_cast< float >( letters.m_height ) / 2.0f ) );

		return caption;
	}

	float caption_shown( const step_t& step, const caption_time_t& time ) noexcept {
		if( step.m_part != part_t::fall && step.m_part != part_t::gather )
			return 0.0f;

		const float seconds = static_cast< float >( step.m_number - time.m_from ) / pictures_per_second;
		const float come    = softly( ( seconds - comes_at ) / comes_for );

		// it leaves with the fall, or once it was taken away.
		const std::int32_t gathered = step.m_part == part_t::gather ? step.m_picture : 0;
		const std::int32_t leaving  = std::max( gathered, step.m_number - time.m_until );
		const float        left     = 1.0f - softly( static_cast< float >( leaving ) / pictures_per_second / goes_for );

		const float breath = 0.5f - 0.5f * std::cos( full_turn * seconds / breath_seconds );
		return come * left * ( breathed_out + ( breathed_in - breathed_out ) * breath );
	}
}
