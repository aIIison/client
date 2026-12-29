#include "ui_fonts.h"

#include "files.h"
#include "text.h"
#include "ui_backend.h"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace p2sr {
	namespace {
		// where an OS keeps a font for each script, most complete first.
		// "%" stands for the Windows folder; Linux paths are absolute.
		// (CJK fonts cover Hangul too, so they follow Korean's own.)
		const char* const cjk_fonts[]{
		    "%/Fonts/msyh.ttc",
		    "%/Fonts/YuGothR.ttc",
		    "%/Fonts/msgothic.ttc",
		    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
		    "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
		    "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc",
		    "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
		    nullptr,
		};

		const char* const hangul_fonts[]{
		    "%/Fonts/malgun.ttf",
		    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
		    "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
		    "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc",
		    "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
		    nullptr,
		};

		const char* const other_fonts[]{
		    "%/Fonts/segoeui.ttf",
		    "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
		    "/usr/share/fonts/noto/NotoSans-Regular.ttf",
		    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
		    "/usr/share/fonts/TTF/DejaVuSans.ttf",
		    "/usr/share/fonts/dejavu/DejaVuSans.ttf",
		    nullptr,
		};

		// characters from m_first to m_last, both included.
		struct character_range_t {
			std::uint32_t m_first;
			std::uint32_t m_last;
		};

		// Latin, Greek, Cyrillic, punctuation and symbols: the theme's fonts have them.
		constexpr character_range_t theme_ranges[]{
		    { 0x0000, 0x052F },
		    { 0x1D00, 0x2BFF },
		    { 0x2C60, 0x2C7F },
		    { 0xA640, 0xA7FF },
		};

		constexpr character_range_t hangul_ranges[]{
		    { 0x1100, 0x11FF },
		    { 0x3130, 0x318F },
		    { 0xA960, 0xA97F },
		    { 0xAC00, 0xD7FF },
		};

		constexpr character_range_t cjk_ranges[]{
		    { 0x2E80, 0x9FFF },
		    { 0xF900, 0xFAFF },
		    { 0xFE30, 0xFE4F },
		    { 0xFF00, 0xFFEF },
		    { 0x20000, 0x31FFF },
		};

		// surrogates, private use, specials, emoji and other pictographs: no font is looked for.
		constexpr character_range_t skipped_ranges[]{
		    { 0xD800, 0xF8FF },
		    { 0xFFF0, 0xFFFFFFFF },
		};

		template < std::size_t count >
		bool in_ranges( std::uint32_t character, const character_range_t ( &ranges )[ count ] ) noexcept {
			for( const character_range_t& range : ranges ) {
				if( character >= range.m_first && character <= range.m_last )
					return true;
			}

			return false;
		}

		// the script a fallback face is needed for; 0 for none. the first match
		// counts, since some ranges lie inside later ones.
		std::uint32_t script_of( std::uint32_t character ) noexcept {
			if( in_ranges( character, theme_ranges ) )
				return 0;

			if( in_ranges( character, hangul_ranges ) )
				return font_script_hangul;

			if( in_ranges( character, cjk_ranges ) )
				return font_script_cjk;

			if( in_ranges( character, skipped_ranges ) )
				return 0;

			return font_script_other;
		}

		// Some installed collections use outlines our FreeType build cannot read. Probe the same face RmlUi will use.
		bool supported_font( const std::string& path ) {
			FT_Library library{ };
			if( FT_Init_FreeType( &library ) != 0 )
				return false;

			FT_Face    face{ };
			const bool opened = FT_New_Face( library, path.c_str( ), 0, &face ) == 0;
			if( opened )
				FT_Done_Face( face );

			FT_Done_FreeType( library );
			return opened;
		}

		// the first usable candidate on this computer; empty for none.
		std::string first_font( const char* const* candidates ) {
			const char* windows = std::getenv( "WINDIR" );

			for( ; *candidates; ++candidates ) {
				std::string path = *candidates;

				// %WINDIR%, whichever drive Windows is on.
				if( path[ 0 ] == '%' ) {
					if( !windows || !windows[ 0 ] )
						continue;

					path.replace( 0, 1, windows );
				}

				if( file_exists( path ) && supported_font( path ) )
					return path;
			}

			return { };
		}

		std::uint32_t              g_tried{ };  // the scripts looked for already
		std::vector< std::string > g_loaded;    // one file may serve two scripts
	}

	std::uint32_t missing_font_scripts( const char* text ) noexcept {
		std::uint32_t scripts{ };

		if( !text )
			return scripts;

		auto at = reinterpret_cast< const unsigned char* >( text );
		while( const std::uint32_t character = next_character( at ) ) {
			// broken bytes come as the replacement character.
			if( character != 0xFFFD )
				scripts |= script_of( character );
		}

		return scripts;
	}

	std::uint32_t load_fallback_fonts( std::uint32_t scripts ) {
		static constexpr std::pair< std::uint32_t, const char* const* > fonts[]{
		    { font_script_cjk, cjk_fonts },
		    { font_script_hangul, hangul_fonts },
		    { font_script_other, other_fonts },
		};

		std::uint32_t loaded{ };

		for( const auto& [ script, candidates ] : fonts ) {
			if( ( scripts & script ) == 0 || ( g_tried & script ) != 0 )
				continue;

			// looked for once, found or not: the disk isn't asked again.
			g_tried |= script;
			const std::string path = first_font( candidates );
			if( path.empty( ) || !UiBackend::alive( ) )
				continue;

			loaded |= script;

			// another script brought the same file already.
			if( std::find( g_loaded.begin( ), g_loaded.end( ), path ) != g_loaded.end( ) )
				continue;

			// the presenting thread loads it.
			g_loaded.push_back( path );
			ui_command_t add{ };
			add.m_kind  = ui_command_t::kind_t::add_font;
			add.m_text  = path;
			add.m_value = 1;
			UiBackend::instance( ).queue( std::move( add ) );
		}

		return loaded;
	}
}
