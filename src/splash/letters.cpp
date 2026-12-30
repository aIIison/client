#include "letters.h"

#include "files.h"
#include "text.h"

#include FT_OUTLINE_H

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace p2sr::splash {
	namespace {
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
	}

	Font::Font( const std::string& file, std::int32_t pixels ) {
		if( !read_file( file, m_bytes ) || FT_Init_FreeType( &m_library ) != 0 )
			return;

		const auto* const bytes  = reinterpret_cast< const FT_Byte* >( m_bytes.data( ) );
		const auto        length = static_cast< FT_Long >( m_bytes.size( ) );

		m_opened = FT_New_Memory_Face( m_library, bytes, length, 0, &m_face ) == 0 &&
		           FT_Set_Pixel_Sizes( m_face, 0, static_cast< FT_UInt >( pixels ) ) == 0;
	}

	Font::~Font( ) {
		if( m_face )
			FT_Done_Face( m_face );

		if( m_library )
			FT_Done_FreeType( m_library );
	}

	// a letter's shape. how far it moves the pen, in pixels; 0 when the font doesn't have it.
	float Font::load( std::uint32_t character ) {
		if( FT_Load_Char( m_face, character, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP ) != 0 )
			return 0.0f;

		return static_cast< float >( m_face->glyph->linearHoriAdvance ) / 65536.0f;
	}

	float Font::width( const std::string& text ) {
		float width = 0.0f;

		auto at = reinterpret_cast< const unsigned char* >( text.c_str( ) );
		while( const std::uint32_t character = next_character( at ) )
			width += load( character );

		return width;
	}

	void Font::write( const std::string& text, float left, std::int32_t baseline, image_t& picture ) {
		float pen = left;

		auto at = reinterpret_cast< const unsigned char* >( text.c_str( ) );
		while( const std::uint32_t character = next_character( at ) ) {
			const float        advance = load( character );
			const FT_GlyphSlot letter  = m_face->glyph;

			// the part of a pixel goes into the letter's shape.
			FT_Outline_Translate( &letter->outline, std::lround( ( pen - std::floor( pen ) ) * 64.0f ), 0 );
			if( FT_Render_Glyph( letter, FT_RENDER_MODE_NORMAL ) == 0 )
				copy_letter( letter->bitmap, picture, static_cast< std::int32_t >( pen ) + letter->bitmap_left,
				             baseline - letter->bitmap_top );

			pen += advance;
		}
	}

	float softly( float share ) noexcept {
		const float inside = std::clamp( share, 0.0f, 1.0f );
		return inside * inside * ( 3.0f - 2.0f * inside );
	}
}
