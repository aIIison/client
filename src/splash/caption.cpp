#include "caption.h"

#include "files.h"
#include "text.h"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace p2sr::splash {
	namespace {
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

		// the font at a size, for as long as the line is drawn.
		class Font {
		public:
			Font( const std::string& file, std::int32_t pixels ) {
				if( !read_file( file, m_bytes ) || FT_Init_FreeType( &m_library ) != 0 )
					return;

				const auto* const bytes  = reinterpret_cast< const FT_Byte* >( m_bytes.data( ) );
				const auto        length = static_cast< FT_Long >( m_bytes.size( ) );

				m_opened = FT_New_Memory_Face( m_library, bytes, length, 0, &m_face ) == 0 &&
				           FT_Set_Pixel_Sizes( m_face, 0, static_cast< FT_UInt >( pixels ) ) == 0;
			}

			~Font( ) {
				if( m_face )
					FT_Done_Face( m_face );

				if( m_library )
					FT_Done_FreeType( m_library );
			}

			Font( const Font& )            = delete;
			Font& operator=( const Font& ) = delete;

			bool opened( ) const noexcept {
				return m_opened;
			}

			// a letter's shape. how far it moves the pen, in pixels; 0 when the font doesn't have it.
			float load( std::uint32_t character ) {
				if( FT_Load_Char( m_face, character, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP ) != 0 )
					return 0.0f;

				return static_cast< float >( m_face->glyph->linearHoriAdvance ) / 65536.0f;
			}

			// draws the loaded letter, its left edge where the pen is, between two pixels too.
			FT_GlyphSlot draw( float pen ) {
				const FT_GlyphSlot letter = m_face->glyph;
				FT_Outline_Translate( &letter->outline, std::lround( ( pen - std::floor( pen ) ) * 64.0f ), 0 );

				return FT_Render_Glyph( letter, FT_RENDER_MODE_NORMAL ) == 0 ? letter : nullptr;
			}

		private:
			std::string m_bytes;  // the face reads them as it goes
			FT_Library  m_library{ };
			FT_Face     m_face{ };
			bool        m_opened{ };
		};

		float width_of( Font& font, const std::string& text ) {
			float width = 0.0f;

			auto at = reinterpret_cast< const unsigned char* >( text.c_str( ) );
			while( const std::uint32_t character = next_character( at ) )
				width += font.load( character );

			return width;
		}

		// a letter's pixels into the picture's fourth channel, its top left at x and y.
		void copy_letter( const FT_Bitmap& letter, image_t& picture, std::int32_t x, std::int32_t y ) {
			for( std::int32_t row = 0; row < static_cast< std::int32_t >( letter.rows ); ++row ) {
				for( std::int32_t column = 0; column < static_cast< std::int32_t >( letter.width ); ++column ) {
					const std::int32_t to_x = x + column;
					const std::int32_t to_y = y + row;
					if( to_x < 0 || to_y < 0 || to_x >= picture.m_width || to_y >= picture.m_height )
						continue;

					// two letters may share a pixel.
					auto& pixel = picture.m_pixels[ static_cast< std::size_t >( to_y * picture.m_width + to_x ) * 4 + 3 ];
					pixel       = std::max( pixel, letter.buffer[ row * letter.pitch + column ] );
				}
			}
		}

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

		// from 0 to 1, slow at both ends.
		float softly( float share ) noexcept {
			const float inside = std::clamp( share, 0.0f, 1.0f );
			return inside * inside * ( 3.0f - 2.0f * inside );
		}
	}

	image_t draw_caption( const std::string& font_file, const std::string& text, std::int32_t window_height ) {
		const auto         share = static_cast< std::int32_t >( std::lround( window_height * letter_share ) );
		const std::int32_t size  = std::max( least_letters, share );

		Font font{ font_file, size };
		if( !font.opened( ) )
			return { };

		// the shadow needs as much room around the line as a letter.
		image_t letters{ };
		letters.m_width  = static_cast< std::int32_t >( std::ceil( width_of( font, text ) ) ) + size * 2;
		letters.m_height = size * 3;
		letters.m_pixels.resize( static_cast< std::size_t >( letters.m_width * letters.m_height ) * 4 );

		float              pen      = static_cast< float >( size );
		const std::int32_t baseline = size * 2 - size / 7;

		auto at = reinterpret_cast< const unsigned char* >( text.c_str( ) );
		while( const std::uint32_t character = next_character( at ) ) {
			const float advance = font.load( character );

			if( const FT_GlyphSlot letter = font.draw( pen ) )
				copy_letter( letter->bitmap, letters, static_cast< std::int32_t >( pen ) + letter->bitmap_left,
				             baseline - letter->bitmap_top );

			pen += advance;
		}

		image_t picture = blurred( letters, std::max( 1, size / 7 ) );
		lay_over( letters, picture );

		return picture;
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
