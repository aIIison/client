#include "ui_image.h"

#include <algorithm>
#include <cstring>

namespace p2sr {
	namespace {
		// the 18-byte TGA header, read field by field: the file is little
		// endian and the struct would need packing to map it directly.
		struct tga_header_t {
			std::uint8_t  m_id_length;
			std::uint8_t  m_colour_map_type;
			std::uint8_t  m_image_type;
			std::uint16_t m_width;
			std::uint16_t m_height;
			std::uint8_t  m_bits_per_pixel;
			std::uint8_t  m_descriptor;
		};

		constexpr std::size_t header_size{ 18 };

		std::uint16_t read16( const std::uint8_t* data ) noexcept {
			return static_cast< std::uint16_t >( data[ 0 ] | ( data[ 1 ] << 8 ) );
		}

		// one BGR(A) pixel to RGBA.
		void store( const std::uint8_t* source, std::size_t bytes, std::uint8_t* target ) noexcept {
			target[ 0 ] = source[ 2 ];
			target[ 1 ] = source[ 1 ];
			target[ 2 ] = source[ 0 ];
			target[ 3 ] = bytes == 4 ? source[ 3 ] : 255;
		}

		// what is left of a TGA's pixel data, and the RGBA pixels it fills, in file order.
		struct tga_pixels_t {
			const std::uint8_t*          m_data;
			std::size_t                  m_size;
			std::size_t                  m_bytes;  // per pixel in the file: 3 or 4
			std::vector< std::uint8_t >& m_out;
			std::size_t                  m_written{ };

			std::size_t missing( ) const noexcept {
				return m_out.size( ) / 4 - m_written;
			}

			// the next count pixels of the file; false when it ends early.
			bool copy( std::size_t count ) {
				if( m_size < m_bytes * count )
					return false;

				for( std::size_t index = 0; index < count; ++index )
					store( m_data + index * m_bytes, m_bytes, &m_out[ ( m_written + index ) * 4 ] );

				m_data += m_bytes * count;
				m_size -= m_bytes * count;
				m_written += count;

				return true;
			}

			// the next pixel of the file, count times.
			bool repeat( std::size_t count ) {
				if( m_size < m_bytes )
					return false;

				for( std::size_t index = 0; index < count; ++index )
					store( m_data, m_bytes, &m_out[ ( m_written + index ) * 4 ] );

				m_data += m_bytes;
				m_size -= m_bytes;
				m_written += count;

				return true;
			}
		};

		// run-length coded pixels: packets of one pixel repeated or of several
		// as they are. false when the file ends early or a packet runs too long.
		bool read_packets( tga_pixels_t& pixels ) {
			while( pixels.missing( ) > 0 ) {
				if( pixels.m_size == 0 )
					return false;

				const std::uint8_t packet = *pixels.m_data++;
				--pixels.m_size;

				// the top bit says how: one pixel repeated, or that many plain ones.
				const std::size_t count = ( packet & 0x7Fu ) + 1u;
				if( count > pixels.missing( ) )
					return false;

				const bool read = packet & 0x80u ? pixels.repeat( count ) : pixels.copy( count );
				if( !read )
					return false;
			}

			return true;
		}
	}

	bool decode_tga( const std::uint8_t* data, std::size_t size, image_t& out ) {
		out = { };

		if( !data || size < header_size )
			return false;

		// the fields that matter here.
		tga_header_t header{ };
		header.m_id_length       = data[ 0 ];
		header.m_colour_map_type = data[ 1 ];
		header.m_image_type      = data[ 2 ];
		header.m_width           = read16( data + 12 );
		header.m_height          = read16( data + 14 );
		header.m_bits_per_pixel  = data[ 16 ];
		header.m_descriptor      = data[ 17 ];

		// only true-colour images without a palette, plain or run-length coded.
		const bool rle = header.m_image_type == 10;
		if( ( header.m_image_type != 2 && !rle ) || header.m_colour_map_type != 0 )

			return false;

		if( header.m_bits_per_pixel != 24 && header.m_bits_per_pixel != 32 )
			return false;

		if( header.m_width == 0 || header.m_height == 0 )
			return false;

		if( header.m_width > max_image_side || header.m_height > max_image_side )
			return false;

		const std::size_t bytes  = header.m_bits_per_pixel / 8u;
		const std::size_t pixels = static_cast< std::size_t >( header.m_width ) * header.m_height;

		// the pixels follow the header and the id.
		const std::size_t offset = header_size + header.m_id_length;
		if( offset > size )
			return false;

		std::vector< std::uint8_t > decoded( pixels * 4 );

		tga_pixels_t source{ data + offset, size - offset, bytes, decoded };
		if( !( rle ? read_packets( source ) : source.copy( pixels ) ) )
			return false;

		// bit 5 of the descriptor set means the first row in the file is the
		// top; otherwise rows run bottom to top.
		const bool        top_first = ( header.m_descriptor & 0x20u ) != 0;
		const std::size_t row       = static_cast< std::size_t >( header.m_width ) * 4;
		out.m_width                 = header.m_width;
		out.m_height                = header.m_height;
		out.m_pixels.resize( decoded.size( ) );

		for( std::size_t y = 0; y < header.m_height; ++y ) {
			const std::size_t from = top_first ? y : header.m_height - 1 - y;
			std::memcpy( &out.m_pixels[ y * row ], &decoded[ from * row ], row );
		}

		premultiply_alpha( out.m_pixels.data( ), pixels );

		return true;
	}

	bool decode_image( const std::uint8_t* data, std::size_t size, image_t& out ) {
		if( png_file( data, size ) )
			return decode_png( data, size, out );

		// a JPEG starts with these two bytes.
		const bool large_enough = data && size >= 2;

		if( large_enough && data[ 0 ] == 0xFF && data[ 1 ] == 0xD8 )
			return decode_jpeg( data, size, out );

		return decode_tga( data, size, out );
	}

	// -- scaling --

	namespace {
		// the part of a picture one pixel of the scaled one covers, in the picture's pixels.
		struct area_t {
			float m_left;
			float m_top;
			float m_right;
			float m_bottom;
		};

		// how much of the pixel that starts at place lies between from and to.
		float covered( std::int32_t place, float from, float to ) noexcept {
			const float start = static_cast< float >( place );

			return std::min( to, start + 1.0f ) - std::max( from, start );
		}

		// how far apart the pixels read are, in an area this many pixels wide: four to a side are enough for its mean, and a
		// large picture is shrunk in a tenth of the time.
		std::int32_t stride_in( float side ) noexcept {
			return std::max( 1, static_cast< std::int32_t >( side / 4.0f ) );
		}

		// the mean of the pixels in the area, each by how much of it the area covers.
		void write_mean( const image_t& picture, const area_t& area, std::uint8_t* target ) noexcept {
			float sums[ 4 ]{ };
			float weights{ };

			const std::int32_t stride = stride_in( area.m_right - area.m_left );

			const auto last_row    = std::min( static_cast< std::int32_t >( area.m_bottom ), picture.m_height - 1 );
			const auto last_column = std::min( static_cast< std::int32_t >( area.m_right ), picture.m_width - 1 );

			for( auto y = static_cast< std::int32_t >( area.m_top ); y <= last_row; y += stride ) {
				const float down = covered( y, area.m_top, area.m_bottom );

				for( auto x = static_cast< std::int32_t >( area.m_left ); x <= last_column; x += stride ) {
					const float       weight = down * covered( x, area.m_left, area.m_right );
					const std::size_t pixel  = static_cast< std::size_t >( y ) * static_cast< std::size_t >( picture.m_width ) +
					                          static_cast< std::size_t >( x );

					for( std::size_t channel = 0; channel < 4; ++channel )
						sums[ channel ] += weight * picture.m_pixels[ pixel * 4 + channel ];

					weights += weight;
				}
			}

			for( std::size_t channel = 0; channel < 4; ++channel )
				target[ channel ] = static_cast< std::uint8_t >( sums[ channel ] / weights + 0.5f );
		}
	}

	image_t scaled_to_fill( const image_t& picture, std::int32_t width, std::int32_t height ) {
		if( picture.m_pixels.empty( ) || width <= 0 || height <= 0 )
			return { };

		image_t scaled;
		scaled.m_width  = width;
		scaled.m_height = height;
		scaled.m_pixels.resize( static_cast< std::size_t >( width ) * static_cast< std::size_t >( height ) * 4 );

		// how many of the picture's pixels one of the scaled ones is wide: the side that fits tighter decides.
		const float across = static_cast< float >( picture.m_width ) / static_cast< float >( width );
		const float down   = static_cast< float >( picture.m_height ) / static_cast< float >( height );
		const float step   = std::min( across, down );

		// where the part that shows starts.
		const float left = ( static_cast< float >( picture.m_width ) - step * static_cast< float >( width ) ) * 0.5f;
		const float top  = ( static_cast< float >( picture.m_height ) - step * static_cast< float >( height ) ) * 0.5f;

		std::uint8_t* target = scaled.m_pixels.data( );

		for( std::int32_t y = 0; y < height; ++y ) {
			for( std::int32_t x = 0; x < width; ++x, target += 4 ) {
				area_t area{ };
				area.m_left   = left + step * static_cast< float >( x );
				area.m_top    = top + step * static_cast< float >( y );
				area.m_right  = area.m_left + step;
				area.m_bottom = area.m_top + step;

				write_mean( picture, area, target );
			}
		}

		return scaled;
	}

	// -- blurring --

	namespace {
		// the mean of the pixels up to radius places before and after this one, along its row or down its column. past
		// the picture's edge its last pixel counts again.
		void write_line_mean( const image_t& picture, std::int32_t x, std::int32_t y, std::int32_t radius, bool down,
		                      std::uint8_t* target ) noexcept {
			std::int32_t sums[ 4 ]{ };

			for( std::int32_t offset = -radius; offset <= radius; ++offset ) {
				const std::int32_t column = std::clamp( down ? x : x + offset, 0, picture.m_width - 1 );
				const std::int32_t row    = std::clamp( down ? y + offset : y, 0, picture.m_height - 1 );
				const auto         pixel  = static_cast< std::size_t >( row * picture.m_width + column );

				for( std::size_t channel = 0; channel < 4; ++channel )
					sums[ channel ] += picture.m_pixels[ pixel * 4 + channel ];
			}

			const std::int32_t count = radius * 2 + 1;

			for( std::size_t channel = 0; channel < 4; ++channel )
				target[ channel ] = static_cast< std::uint8_t >( ( sums[ channel ] + radius ) / count );
		}

		void blur_lines( const image_t& picture, std::int32_t radius, bool down, image_t& softer ) {
			std::uint8_t* target = softer.m_pixels.data( );

			for( std::int32_t y = 0; y < picture.m_height; ++y ) {
				for( std::int32_t x = 0; x < picture.m_width; ++x, target += 4 )
					write_line_mean( picture, x, y, radius, down, target );
			}
		}
	}

	image_t blurred( image_t picture, std::int32_t radius ) {
		image_t softer = picture;

		for( int pass = 0; pass < 3; ++pass ) {
			blur_lines( picture, radius, false, softer );
			blur_lines( softer, radius, true, picture );
		}

		return picture;
	}

	void premultiply_alpha( std::uint8_t* rgba, std::size_t pixels ) noexcept {
		for( std::size_t index = 0; index < pixels; ++index ) {
			std::uint8_t*      pixel = rgba + index * 4;
			const unsigned int alpha = pixel[ 3 ];

			for( int channel = 0; channel < 3; ++channel )
				pixel[ channel ] = static_cast< std::uint8_t >( ( pixel[ channel ] * alpha + 127u ) / 255u );
		}
	}
}
