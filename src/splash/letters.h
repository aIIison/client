#pragma once

#include "render/ui_image.h"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <cstdint>
#include <string>

// text on the film. its program has nothing of the client's UI, so it draws the letters of the client's fonts itself.
namespace p2sr::splash {
	// a font at a size, for as long as something is written with it.
	class Font {
	public:
		Font( const std::string& file, std::int32_t pixels );
		~Font( );
		Font( const Font& )            = delete;
		Font& operator=( const Font& ) = delete;

		bool opened( ) const noexcept {
			return m_opened;
		}

		// how long a line of text is, in pixels.
		float width( const std::string& text );

		// writes a line into the picture's fourth channel, from left on, which may be between two pixels.
		void write( const std::string& text, float left, std::int32_t baseline, image_t& picture );

	private:
		float load( std::uint32_t character );

		std::string m_bytes;  // the face reads them as it goes
		FT_Library  m_library{ };
		FT_Face     m_face{ };
		bool        m_opened{ };
	};

	// from 0 to 1, slow at both ends.
	float softly( float share ) noexcept;
}
