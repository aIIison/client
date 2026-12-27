#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace p2sr {
	// a decoded image: tightly packed 8-bit RGBA rows, top row first, colour premultiplied by alpha (what RmlUi's
	// render interface expects). a game texture stays in its DXT1 blocks, which the graphics card reads as they are.
	struct image_t {
		std::int32_t                m_width{ };
		std::int32_t                m_height{ };
		std::vector< std::uint8_t > m_pixels;
		bool                        m_dxt1{ };         // m_pixels holds blocks instead of rows
		std::int32_t                m_shown_width{ };  // when it is drawn in another shape than its pixels'; 0: it isn't
	};

	// the largest image decoded, per side; larger files are refused.
	inline constexpr std::int32_t max_image_side{ 8192 };

	// decode a TGA file: true-colour, uncompressed (type 2) or RLE (type 10),
	// 24 or 32 bits per pixel, either row order. false for anything else or
	// a truncated file; out is then empty.
	bool decode_tga( const std::uint8_t* data, std::size_t size, image_t& out );

	// decode a baseline JPEG (ui_jpeg.cpp), what scripts/chamber_images.py writes: Huffman coded, 8-bit, greyscale or
	// YCbCr with chroma sampled 1x or 2x, one scan with every component, restart markers allowed. false for
	// progressive, arithmetic or broken files; out is then empty.
	bool decode_jpeg( const std::uint8_t* data, std::size_t size, image_t& out );

	// whether the data starts with PNG's signature.
	bool png_file( const std::uint8_t* data, std::size_t size ) noexcept;

	// decode a PNG file (ui_png.cpp, stb_image): any colour type and bit depth, interlaced or not, as 8-bit RGBA.
	// premultiplied false keeps straight alpha, for add_ui_image (ui_images.h). false for a broken or truncated file
	// or one over max_image_side; out is then empty.
	bool decode_png( const std::uint8_t* data, std::size_t size, image_t& out, bool premultiplied = true );

	// decode a PNG or any JPEG, progressive ones too (ui_png.cpp, stb_image), as straight-alpha RGBA for add_ui_image.
	// for pictures from outside: one with a side over max_side is refused before its pixels take any memory. false for
	// anything else or a broken file; out is then empty.
	bool decode_picture( const std::uint8_t* data, std::size_t size, std::int32_t max_side, image_t& out );

	// encode 32-bit rows in blue, green, red, unused order (a D3D9 X8R8G8B8 surface), top row first and pitch bytes
	// apart, as an opaque RGB PNG file (ui_png.cpp): each row filtered and the whole deflated with fixed Huffman
	// codes. empty for no pixels.
	std::string encode_png( const std::uint8_t* bgrx, std::int32_t width, std::int32_t height, std::size_t pitch );

	// the full picture of a game texture's file, as its blocks (ui_vtf.cpp). false for one that isn't a still picture in
	// DXT1; out is then empty.
	bool decode_vtf( const std::uint8_t* data, std::size_t size, image_t& out );

	// a PNG, JPEG or TGA file, told apart by its first bytes.
	bool decode_image( const std::uint8_t* data, std::size_t size, image_t& out );

	// the picture's middle scaled to width x height, so that it fills all of it: what sticks out at two sides is cut.
	// each pixel is the mean of what it covers, or of an even share of that in a much larger picture.
	image_t scaled_to_fill( const image_t& picture, std::int32_t width, std::int32_t height );

	// the picture softened (ui_blur.cpp): three box blurs that each take radius pixels to every side, which together look like a
	// Gaussian one. its cost grows with the pixels and the radius, so shrink a large picture first.
	image_t blurred( image_t picture, std::int32_t radius );

	// premultiply straight-alpha RGBA in place.
	void premultiply_alpha( std::uint8_t* rgba, std::size_t pixels ) noexcept;
}
