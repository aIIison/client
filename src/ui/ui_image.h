#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace p2sr {
	// a decoded image: tightly packed 8-bit RGBA rows, top row first, colour
	// premultiplied by alpha (what RmlUi's render interface expects).
	struct image_t {
		std::int32_t                m_width{ };
		std::int32_t                m_height{ };
		std::vector< std::uint8_t > m_pixels;
	};

	// the largest image decoded, per side; larger files are refused.
	inline constexpr std::int32_t max_image_side{ 8192 };

	// decode a TGA file: true-colour, uncompressed (type 2) or RLE (type 10),
	// 24 or 32 bits per pixel, either row order. false for anything else or
	// a truncated file; out is then empty.
	bool decode_tga( const std::uint8_t* data, std::size_t size, image_t& out );

	// decode a baseline JPEG (ui_jpeg.cpp), what scripts/chamber_images.py
	// writes: Huffman coded, 8-bit, greyscale or YCbCr with chroma sampled
	// 1x or 2x, one scan with every component, restart markers allowed.
	// false for progressive, arithmetic or broken files; out is then empty.
	bool decode_jpeg( const std::uint8_t* data, std::size_t size, image_t& out );

	// a JPEG or TGA file, told apart by its first bytes.
	bool decode_image( const std::uint8_t* data, std::size_t size, image_t& out );

	// premultiply straight-alpha RGBA in place.
	void premultiply_alpha( std::uint8_t* rgba, std::size_t pixels ) noexcept;
}
