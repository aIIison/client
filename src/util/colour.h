#pragma once

#include <cstddef>
#include <cstdint>

// colours as players type them and as a colour picker moves them: hex text, 8-bit channels, and hue, saturation
// and value. nothing here allocates.
namespace p2sr {
	// one colour, straight (not premultiplied) alpha.
	struct rgba_t {
		std::uint8_t m_r{ };
		std::uint8_t m_g{ };
		std::uint8_t m_b{ };
		std::uint8_t m_a{ 255 };

		bool operator==( const rgba_t& other ) const noexcept {
			return m_r == other.m_r && m_g == other.m_g && m_b == other.m_b && m_a == other.m_a;
		}

		bool operator!=( const rgba_t& other ) const noexcept {
			return !( *this == other );
		}
	};

	// hue in degrees [0, 360), saturation and value in [0, 1].
	struct hsv_t {
		float m_h{ };
		float m_s{ };
		float m_v{ };
	};

	// a colour as 0xAARRGGBB with another alpha, clamped to 0 to 255.
	std::uint32_t with_alpha( std::uint32_t colour, std::int32_t alpha ) noexcept;

	// how a colour is written: "#RRGGBB", or "#RRGGBBAA" with its alpha.
	enum class colour_format_t : std::uint8_t {
		none,  // not a colour
		rgb,
		rgba,
	};

	// hex text as a colour: "#RGB", "#RGBA", "#RRGGBB" or "#RRGGBBAA", the '#' optional, either case, blanks around it
	// ignored. Without alpha digits the alpha is 255. format says which kind it was (rgb for the short "#RGB" too).
	// false, leaving out as it was, for anything else.
	bool parse_hex_colour( const char* text, rgba_t& out, colour_format_t* format = nullptr ) noexcept;

	// the format a text is written in; none when it isn't a colour. A colour
	// setting's default says how its value is stored.
	colour_format_t hex_format( const char* text ) noexcept;

	// "#RRGGBB" or "#RRGGBBAA", upper case; out holds at least 10 bytes.
	// none writes "".
	void format_hex_colour( const rgba_t& colour, colour_format_t format, char* out, std::size_t size ) noexcept;

	// a channel as typed: a whole number 0 to 255, blanks around it ignored.
	// false, leaving out as it was, for anything else.
	bool parse_channel( const char* text, std::uint8_t& out ) noexcept;

	// the colour's hue, saturation and value. A grey has no hue: it comes
	// out 0, so a picker keeps its own hue while the colour is grey.
	hsv_t to_hsv( const rgba_t& colour ) noexcept;

	// the colour of a hue, saturation and value (each clamped, the hue
	// wrapped), with alpha.
	rgba_t from_hsv( const hsv_t& hsv, std::uint8_t alpha = 255 ) noexcept;
}
