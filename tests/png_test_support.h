#pragma once

#include "files.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// pictures made for a test.
namespace p2sr::tests {
	inline void put_u32( std::string& out, std::uint32_t value ) {
		// PNG numbers are big-endian.
		out += static_cast< char >( value >> 24 );
		out += static_cast< char >( value >> 16 );
		out += static_cast< char >( value >> 8 );
		out += static_cast< char >( value );
	}

	inline void put_chunk( std::string& out, const char* type, const std::string& data ) {
		put_u32( out, static_cast< std::uint32_t >( data.size( ) ) );
		const std::string body = std::string( type, 4 ) + data;
		out += body;
		put_u32( out, crc32( body.data( ), body.size( ) ) );
	}

	// a PNG of straight RGBA pixels (8-bit, colour type 6), its zlib stream in stored blocks: enough to check what reads
	// pictures without checked-in ones.
	inline std::string make_png( std::uint32_t width, std::uint32_t height, const std::vector< std::uint8_t >& rgba ) {
		// the rows, each behind its filter byte.
		std::string raw;

		for( std::uint32_t y = 0; y < height; ++y ) {
			raw += '\0';  // filter: none
			raw.append( reinterpret_cast< const char* >( rgba.data( ) ) +
			                static_cast< std::size_t >( y ) * width * 4,
			            static_cast< std::size_t >( width ) * 4 );
		}

		// wrap them in stored zlib blocks.
		std::string zlib{ '\x78', '\x01' };
		std::size_t at = 0;

		do {
			const std::size_t length = std::min< std::size_t >( raw.size( ) - at, 65535 );
			zlib += static_cast< char >( at + length == raw.size( ) ? 1 : 0 );
			zlib += static_cast< char >( length & 0xFF );
			zlib += static_cast< char >( length >> 8 );
			zlib += static_cast< char >( ~length & 0xFF );
			zlib += static_cast< char >( ( ~length >> 8 ) & 0xFF );
			zlib.append( raw, at, length );
			at += length;
		} while( at < raw.size( ) );

		// end the stream with its adler32.
		std::uint32_t a = 1, b = 0;

		for( const char character : raw ) {
			a = ( a + static_cast< std::uint8_t >( character ) ) % 65521;
			b = ( b + a ) % 65521;
		}

		put_u32( zlib, b << 16 | a );

		// the signature and the three chunks.
		std::string png{ '\x89', 'P', 'N', 'G', '\r', '\n', '\x1A', '\n' };
		std::string header;
		put_u32( header, width );
		put_u32( header, height );
		header += std::string{ '\x08', '\x06', '\0', '\0', '\0' };
		put_chunk( png, "IHDR", header );
		put_chunk( png, "IDAT", zlib );
		put_chunk( png, "IEND", std::string( ) );

		return png;
	}

	// one colour all over.
	inline std::string solid_png( std::uint32_t width, std::uint32_t height, std::uint32_t argb ) {
		std::vector< std::uint8_t > rgba( static_cast< std::size_t >( width ) * height * 4 );

		for( std::size_t index = 0; index < rgba.size( ); index += 4 ) {
			rgba[ index ]     = static_cast< std::uint8_t >( argb >> 16 );
			rgba[ index + 1 ] = static_cast< std::uint8_t >( argb >> 8 );
			rgba[ index + 2 ] = static_cast< std::uint8_t >( argb );
			rgba[ index + 3 ] = static_cast< std::uint8_t >( argb >> 24 );
		}

		return make_png( width, height, rgba );
	}
}
