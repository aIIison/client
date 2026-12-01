#include "ui_fonts.h"

#include "ui_backend.h"

#include <cstdio>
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

		// the next character of UTF-8 text; 0 at the end, 0xFFFD for broken bytes.
		std::uint32_t next_character( const unsigned char*& at ) noexcept {
			const std::uint32_t lead = *at;
			if( lead == 0 )
				return 0;

			++at;
			int           trail{ };
			std::uint32_t value{ };
			if( lead < 0x80 )
				return lead;
			if( ( lead & 0xE0 ) == 0xC0 ) {
				trail = 1;
				value = lead & 0x1F;
			} else if( ( lead & 0xF0 ) == 0xE0 ) {
				trail = 2;
				value = lead & 0x0F;
			} else if( ( lead & 0xF8 ) == 0xF0 ) {
				trail = 3;
				value = lead & 0x07;
			} else {
				return 0xFFFD;
			}
			for( ; trail > 0; --trail ) {
				if( ( *at & 0xC0 ) != 0x80 )
					return 0xFFFD;
				value = ( value << 6 ) | ( *at++ & 0x3F );
			}

			return value;
		}

		std::uint32_t script_of( std::uint32_t character ) noexcept {
			// Latin, Greek, Cyrillic, punctuation and symbols: the theme's fonts.
			if( character < 0x0530 || ( character >= 0x1D00 && character < 0x2C00 ) || ( character >= 0x2C60 && character < 0x2C80 ) || ( character >= 0xA640 && character < 0xA800 ) )
				return 0;
			if( ( character >= 0x1100 && character < 0x1200 ) || ( character >= 0x3130 && character < 0x3190 ) || ( character >= 0xA960 && character < 0xA980 ) || ( character >= 0xAC00 && character < 0xD800 ) )
				return font_script_hangul;
			if( ( character >= 0x2E80 && character < 0xA000 ) || ( character >= 0xF900 && character < 0xFB00 ) || ( character >= 0xFE30 && character < 0xFE50 ) || ( character >= 0xFF00 && character < 0xFFF0 ) || ( character >= 0x20000 && character < 0x32000 ) )
				return font_script_cjk;
			// surrogates, private use, specials, emoji and other pictographs.
			if( ( character >= 0xD800 && character < 0xF900 ) || character >= 0xFFF0 )
				return 0;

			return font_script_other;
		}

		bool exists( const std::string& path ) {
			std::FILE* file = std::fopen( path.c_str( ), "rb" );
			if( !file )
				return false;

			std::fclose( file );
			return true;
		}

		std::string first_font( const char* const* candidates ) {
			const char* windows = std::getenv( "WINDIR" );
			for( ; *candidates; ++candidates ) {
				std::string path = *candidates;
				if( path[ 0 ] == '%' ) {
					if( !windows || !windows[ 0 ] )
						continue;
					path.replace( 0, 1, windows );
				}
				if( exists( path ) )
					return path;
			}

			return { };
		}

		std::uint32_t              g_tried{ };
		std::vector< std::string > g_loaded;  // one file may serve two scripts
	}

	std::uint32_t missing_font_scripts( const char* text ) noexcept {
		std::uint32_t scripts{ };
		if( !text )
			return scripts;

		for( auto at = reinterpret_cast< const unsigned char* >( text ); const std::uint32_t character = next_character( at ); ) {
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
			bool known = false;
			for( const std::string& file : g_loaded )
				known = known || file == path;
			if( known )
				continue;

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
