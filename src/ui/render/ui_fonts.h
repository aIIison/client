#pragma once

#include <cstdint>

// fallback faces for text the theme's fonts can't draw: Inter and JetBrains Mono cover Latin, Greek and Cyrillic, so
// a Steam friend's name in Chinese, Japanese, Korean or another script would show boxes. A font the OS already has
// is loaded as a fallback face the first time text needs it; nothing is shipped. Game thread.
namespace p2sr {
	// the scripts a fallback face is looked for, as bits.
	inline constexpr std::uint32_t font_script_cjk{ 1u << 0 };     // Chinese, Japanese kana and kanji
	inline constexpr std::uint32_t font_script_hangul{ 1u << 1 };  // Korean
	inline constexpr std::uint32_t font_script_other{ 1u << 2 };   // Arabic, Hebrew, Thai, Indic and the rest

	// the scripts of text (UTF-8) the theme's fonts lack, as bits. emoji
	// and broken bytes count as none: no OS font draws them here.
	std::uint32_t missing_font_scripts( const char* text ) noexcept;

	// for each script in scripts not tried yet, the first OS font found for
	// it is loaded as a fallback face (on the presenting thread, once per
	// process). a font is a few megabytes, so only text that needs one loads
	// it. the scripts that got a face this call.
	std::uint32_t load_fallback_fonts( std::uint32_t scripts );
}
