#include "ui_image.h"

#include "files.h"

#include <stb_image.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace p2sr {
	namespace {
		// stbi_image_free on scope exit.
		struct stb_pixels_t {
			stbi_uc* m_pixels{ };

			~stb_pixels_t( ) {
				if( m_pixels )
					stbi_image_free( m_pixels );
			}
		};

		// deflate's bits, least significant first.
		struct bit_writer_t {
			std::string&  m_out;
			std::uint32_t m_bits{ };
			int           m_count{ };

			void put( std::uint32_t value, int count ) {
				m_bits |= value << m_count;
				m_count += count;
				while( m_count >= 8 ) {
					m_out.push_back( static_cast< char >( m_bits & 0xFFu ) );
					m_bits >>= 8;
					m_count -= 8;
				}
			}

			// a Huffman code goes most significant bit first.
			void code( std::uint32_t value, int count ) {
				std::uint32_t reversed = 0;

				for( int bit = 0; bit < count; ++bit )
					reversed |= ( value >> bit & 1u ) << ( count - 1 - bit );

				put( reversed, count );
			}

			void flush( ) {
				if( m_count > 0 )
					put( 0, 8 - m_count );
			}
		};

		// a literal byte or a length's symbol (256 and up) in the fixed codes.
		void put_symbol( bit_writer_t& bits, std::uint32_t symbol ) {
			if( symbol < 144 )
				bits.code( 0x30 + symbol, 8 );
			else if( symbol < 256 )
				bits.code( 0x190 + symbol - 144, 9 );
			else if( symbol < 280 )
				bits.code( symbol - 256, 7 );
			else
				bits.code( 0xC0 + symbol - 280, 8 );
		}

		constexpr std::uint16_t length_base[]{ 3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
		                                       31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
		constexpr std::uint8_t  length_extra[]{ 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
		                                        2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
		constexpr std::uint16_t distance_base[]{ 1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
		                                         33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
		                                         1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
		constexpr std::uint8_t  distance_extra[]{ 0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
		                                          6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

		void put_match( bit_writer_t& bits, std::uint32_t length, std::uint32_t distance ) {
			std::uint32_t code = 28;
			while( length_base[ code ] > length )
				--code;

			put_symbol( bits, 257 + code );
			bits.put( length - length_base[ code ], length_extra[ code ] );

			code = 29;
			while( distance_base[ code ] > distance )
				--code;

			bits.code( code, 5 );
			bits.put( distance - distance_base[ code ], distance_extra[ code ] );
		}

		// the checksum that ends zlib data.
		std::uint32_t adler32( const std::uint8_t* bytes, std::size_t size ) {
			std::uint32_t low  = 1;
			std::uint32_t high = 0;

			for( std::size_t index = 0; index < size; ++index ) {
				low  = ( low + bytes[ index ] ) % 65521u;
				high = ( high + low ) % 65521u;
			}

			return high << 16 | low;
		}

		// zlib data: one fixed-Huffman block, matches found through a hash of
		// the next three bytes and a short chain of earlier places.
		std::string deflate_fixed( const std::string& data ) {
			constexpr std::size_t   window     = 32768;
			constexpr std::size_t   max_length = 258;
			constexpr int           chain      = 16;
			constexpr std::uint32_t hash_bits  = 15;

			std::string out{ '\x78', '\x01' };
			out.reserve( data.size( ) / 4 + 64 );
			bit_writer_t bits{ out };
			bits.put( 1, 1 );  // the last block
			bits.put( 1, 2 );  // fixed codes

			const auto*                 bytes = reinterpret_cast< const std::uint8_t* >( data.data( ) );
			const std::size_t           size  = data.size( );
			std::vector< std::int32_t > head( std::size_t{ 1 } << hash_bits, -1 );
			std::vector< std::int32_t > previous( window, -1 );
			const auto                  hash = [ bytes ]( std::size_t at ) {
                return ( ( static_cast< std::uint32_t >( bytes[ at ] ) << 10 ) ^
                         ( static_cast< std::uint32_t >( bytes[ at + 1 ] ) << 5 ) ^ bytes[ at + 2 ] ) &
                       ( ( 1u << hash_bits ) - 1 );
			};

			const auto insert = [ & ]( std::size_t at ) {
				if( at + 2 >= size )
					return;

				const std::uint32_t key = hash( at );
				previous[ at % window ] = head[ key ];
				head[ key ]             = static_cast< std::int32_t >( at );
			};

			std::size_t at = 0;
			while( at < size ) {
				std::size_t best_length   = 0;
				std::size_t best_distance = 0;

				if( at + 2 < size ) {
					std::int32_t      candidate = head[ hash( at ) ];
					const std::size_t limit     = std::min( max_length, size - at );

					for( int step = 0;
					     step < chain && candidate >= 0 && at - static_cast< std::size_t >( candidate ) <= window;
					     ++step ) {
						const std::size_t from   = static_cast< std::size_t >( candidate );
						std::size_t       length = 0;
						while( length < limit && bytes[ from + length ] == bytes[ at + length ] )
							++length;

						if( length > best_length ) {
							best_length   = length;
							best_distance = at - from;

							if( length == limit )
								break;
						}

						candidate = previous[ from % window ];
					}
				}

				if( best_length >= 3 ) {
					put_match( bits, static_cast< std::uint32_t >( best_length ),
					           static_cast< std::uint32_t >( best_distance ) );

					for( std::size_t offset = 0; offset < best_length; ++offset )
						insert( at + offset );

					at += best_length;
				}
				else {
					put_symbol( bits, bytes[ at ] );
					insert( at );
					++at;
				}
			}

			put_symbol( bits, 256 );
			bits.flush( );

			const std::uint32_t adler = adler32( bytes, size );

			for( int shift = 24; shift >= 0; shift -= 8 )
				out.push_back( static_cast< char >( adler >> shift & 0xFFu ) );

			return out;
		}

		void put_be32( std::string& out, std::uint32_t value ) {
			for( int shift = 24; shift >= 0; shift -= 8 )
				out.push_back( static_cast< char >( value >> shift & 0xFFu ) );
		}

		void put_chunk( std::string& out, const char* type, const std::string& data ) {
			put_be32( out, static_cast< std::uint32_t >( data.size( ) ) );
			const std::size_t start = out.size( );
			out.append( type, 4 );
			out += data;
			put_be32( out, crc32( out.data( ) + start, out.size( ) - start ) );
		}

		std::uint8_t paeth( int left, int up, int up_left ) noexcept {
			const int estimate = left + up - up_left;
			const int to_left  = std::abs( estimate - left );
			const int to_up    = std::abs( estimate - up );
			const int to_both  = std::abs( estimate - up_left );

			return static_cast< std::uint8_t >( to_left <= to_up && to_left <= to_both ? left
			                                    : to_up <= to_both                     ? up
			                                                                           : up_left );
		}
	}

	std::string encode_png( const std::uint8_t* bgrx, std::int32_t width, std::int32_t height, std::size_t pitch ) {
		if( !bgrx || width <= 0 || height <= 0 )
			return { };

		// the rows as RGB, then each one filtered the way that leaves the
		// smallest values (PNG's usual guess at what deflates best).
		const std::size_t                            row_bytes = static_cast< std::size_t >( width ) * 3;
		std::vector< std::uint8_t >                  current( row_bytes );
		std::vector< std::uint8_t >                  above( row_bytes, 0 );
		std::array< std::vector< std::uint8_t >, 5 > filtered;

		for( auto& row : filtered )
			row.resize( row_bytes );

		std::string raw;
		raw.reserve( ( row_bytes + 1 ) * static_cast< std::size_t >( height ) );

		for( std::int32_t y = 0; y < height; ++y ) {
			const std::uint8_t* source = bgrx + static_cast< std::size_t >( y ) * pitch;

			for( std::int32_t x = 0; x < width; ++x ) {
				current[ x * 3 ]     = source[ x * 4 + 2 ];
				current[ x * 3 + 1 ] = source[ x * 4 + 1 ];
				current[ x * 3 + 2 ] = source[ x * 4 ];
			}

			std::size_t   best      = 0;
			std::uint64_t best_cost = std::numeric_limits< std::uint64_t >::max( );

			for( std::size_t filter = 0; filter < filtered.size( ); ++filter ) {
				std::uint64_t cost = 0;

				for( std::size_t index = 0; index < row_bytes; ++index ) {
					const int  left             = index >= 3 ? current[ index - 3 ] : 0;
					const int  up               = above[ index ];
					const int  up_left          = index >= 3 ? above[ index - 3 ] : 0;
					const int  predicted        = filter == 1   ? left
					                              : filter == 2 ? up
					                              : filter == 3 ? ( left + up ) / 2
					                              : filter == 4 ? paeth( left, up, up_left )
					                                            : 0;
					const auto value            = static_cast< std::uint8_t >( current[ index ] - predicted );
					filtered[ filter ][ index ] = value;
					cost += value < 128 ? value : 256 - value;
				}

				if( cost < best_cost ) {
					best_cost = cost;
					best      = filter;
				}
			}

			raw.push_back( static_cast< char >( best ) );
			raw.append( reinterpret_cast< const char* >( filtered[ best ].data( ) ), row_bytes );
			above.swap( current );
		}

		std::string header;
		put_be32( header, static_cast< std::uint32_t >( width ) );
		put_be32( header, static_cast< std::uint32_t >( height ) );
		header += std::string{ '\x08', '\x02', '\x00', '\x00',
		                       '\x00' };  // 8-bit RGB, deflate, adaptive filters, not interlaced

		std::string png{ "\x89PNG\r\n\x1A\n", 8 };
		put_chunk( png, "IHDR", header );
		put_chunk( png, "IDAT", deflate_fixed( raw ) );
		put_chunk( png, "IEND", { } );

		return png;
	}

	bool png_file( const std::uint8_t* data, std::size_t size ) noexcept {
		static constexpr std::uint8_t signature[ 8 ]{ 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
		return data && size >= sizeof( signature ) && std::memcmp( data, signature, sizeof( signature ) ) == 0;
	}

	bool decode_png( const std::uint8_t* data, std::size_t size, image_t& out, bool premultiplied ) {
		out = { };

		if( !png_file( data, size ) || size > static_cast< std::size_t >( std::numeric_limits< int >::max( ) ) )
			return false;

		int width    = 0;
		int height   = 0;
		int channels = 0;

		stb_pixels_t pixels{ stbi_load_from_memory( data, static_cast< int >( size ), &width, &height, &channels, 4 ) };
		if( !pixels.m_pixels || width <= 0 || height <= 0 || width > max_image_side || height > max_image_side )
			return false;

		const std::size_t count = static_cast< std::size_t >( width ) * static_cast< std::size_t >( height );
		out.m_width             = width;
		out.m_height            = height;
		out.m_pixels.assign( pixels.m_pixels, pixels.m_pixels + count * 4 );

		if( premultiplied )
			premultiply_alpha( out.m_pixels.data( ), count );

		return true;
	}
}
