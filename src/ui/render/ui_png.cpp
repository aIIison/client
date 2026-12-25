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
		// -- deflate --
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

		// clang-format off
		constexpr std::uint16_t length_base[]{ 3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
		                                       31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
		constexpr std::uint8_t  length_extra[]{ 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
		                                        2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
		constexpr std::uint16_t distance_base[]{ 1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
		                                         33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
		                                         1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
		constexpr std::uint8_t  distance_extra[]{ 0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
		                                          6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
		// clang-format on

		// an earlier place's bytes again: length of them, from distance back.
		void put_match( bit_writer_t& bits, std::uint32_t length, std::uint32_t distance ) {
			// the last code whose base isn't above the value, then the rest as extra bits.
			std::uint32_t code = 28;
			while( length_base[ code ] > length )
				--code;

			put_symbol( bits, 257 + code );
			bits.put( length - length_base[ code ], length_extra[ code ] );

			// the distance the same way.
			code = 29;
			while( distance_base[ code ] > distance )
				--code;

			bits.code( code, 5 );
			bits.put( distance - distance_base[ code ], distance_extra[ code ] );
		}

		// a number with its most significant byte first, as PNG and zlib write them.
		void put_be32( std::string& out, std::uint32_t value ) {
			for( int shift = 24; shift >= 0; shift -= 8 )
				out.push_back( static_cast< char >( value >> shift & 0xFFu ) );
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

		// what came before, to find matches in: the places of every three
		// bytes, by their hash, each with the earlier place of the same hash.
		class MatchFinder {
		public:
			struct match_t {
				std::size_t m_length{ };
				std::size_t m_distance{ };
			};

			MatchFinder( const std::uint8_t* bytes, std::size_t size )
			    : m_bytes( bytes ), m_size( size ), m_head( std::size_t{ 1 } << hash_bits, -1 ),
			      m_previous( window, -1 ) {
			}

			// remembers the bytes at a place.
			void insert( std::size_t at ) {
				if( at + 2 >= m_size )
					return;

				const std::uint32_t key   = hash( at );
				m_previous[ at % window ] = m_head[ key ];
				m_head[ key ]             = static_cast< std::int32_t >( at );
			}

			// the longest earlier run that repeats at a place; the first ones tried are the nearest.
			match_t longest( std::size_t at ) const {
				match_t best;

				if( at + 2 >= m_size )
					return best;

				// the latest places with the same hash, chain of them at most.
				const std::size_t limit     = std::min( max_length, m_size - at );
				std::int32_t      candidate = m_head[ hash( at ) ];

				for( int step = 0; step < chain && candidate >= 0; ++step ) {
					const std::size_t from = static_cast< std::size_t >( candidate );
					if( at - from > window )
						break;

					std::size_t length = 0;
					while( length < limit && m_bytes[ from + length ] == m_bytes[ at + length ] )
						++length;

					if( length > best.m_length )
						best = { length, at - from };

					if( length == limit )
						break;

					candidate = m_previous[ from % window ];
				}

				return best;
			}

		private:
			static constexpr std::size_t   window{ 32768 };    // how far back deflate reaches
			static constexpr std::size_t   max_length{ 258 };  // the longest match it can write
			static constexpr int           chain{ 16 };        // earlier places tried
			static constexpr std::uint32_t hash_bits{ 15 };

			std::uint32_t hash( std::size_t at ) const noexcept {
				const std::uint32_t first  = m_bytes[ at ];
				const std::uint32_t second = m_bytes[ at + 1 ];
				const std::uint32_t third  = m_bytes[ at + 2 ];

				return ( first << 10 ^ second << 5 ^ third ) & ( ( 1u << hash_bits ) - 1 );
			}

			const std::uint8_t*         m_bytes;
			std::size_t                 m_size;
			std::vector< std::int32_t > m_head;
			std::vector< std::int32_t > m_previous;
		};

		// zlib data: one block with deflate's fixed Huffman codes.
		std::string deflate_fixed( const std::string& data ) {
			std::string out{ '\x78', '\x01' };
			out.reserve( data.size( ) / 4 + 64 );

			bit_writer_t bits{ out };
			bits.put( 1, 1 );  // the last block
			bits.put( 1, 2 );  // fixed codes

			const auto*       bytes = reinterpret_cast< const std::uint8_t* >( data.data( ) );
			const std::size_t size  = data.size( );
			MatchFinder       finder{ bytes, size };

			std::size_t at = 0;
			while( at < size ) {
				const MatchFinder::match_t match = finder.longest( at );

				// under three bytes a match costs more than it saves.
				if( match.m_length < 3 ) {
					put_symbol( bits, bytes[ at ] );
					finder.insert( at );
					++at;
					continue;
				}

				// a match, whose bytes can be repeated later as well.
				put_match( bits, static_cast< std::uint32_t >( match.m_length ),
				           static_cast< std::uint32_t >( match.m_distance ) );

				for( std::size_t offset = 0; offset < match.m_length; ++offset )
					finder.insert( at + offset );

				at += match.m_length;
			}

			// the end of the block, and the checksum of what went in.
			put_symbol( bits, 256 );
			bits.flush( );
			put_be32( out, adler32( bytes, size ) );

			return out;
		}

		// -- PNG --

		// a chunk: its data's length, its type, the data, and the CRC of the last two.
		void put_chunk( std::string& out, const char* type, const std::string& data ) {
			put_be32( out, static_cast< std::uint32_t >( data.size( ) ) );
			const std::size_t start = out.size( );
			out.append( type, 4 );
			out += data;
			put_be32( out, crc32( out.data( ) + start, out.size( ) - start ) );
		}

		// PNG's own guess at a byte: whichever neighbour is closest to left + up - up_left.
		int paeth( int left, int up, int up_left ) noexcept {
			const int estimate = left + up - up_left;
			const int to_left  = std::abs( estimate - left );
			const int to_up    = std::abs( estimate - up );
			const int to_both  = std::abs( estimate - up_left );

			if( to_left <= to_up && to_left <= to_both )
				return left;

			return to_up <= to_both ? up : up_left;
		}

		// PNG's five row filters: each stores a byte as its difference to what its neighbours predict.
		constexpr std::size_t filter_count{ 5 };

		int predicted( std::size_t filter, int left, int up, int up_left ) noexcept {
			switch( filter ) {
			case 1:
				return left;
			case 2:
				return up;
			case 3:
				return ( left + up ) / 2;
			case 4:
				return paeth( left, up, up_left );
			default:
				return 0;
			}
		}

		// a row through one filter, into out. the sum of the values, small
		// differences either way counting little: PNG's usual guess at how well
		// it deflates.
		std::uint64_t filter_row( std::size_t filter, const std::vector< std::uint8_t >& row,
		                          const std::vector< std::uint8_t >& above, std::vector< std::uint8_t >& out ) {
			std::uint64_t cost = 0;

			for( std::size_t index = 0; index < row.size( ); ++index ) {
				// the neighbours it is predicted from, a pixel (3 bytes) back and a row up.
				const int  left    = index >= 3 ? row[ index - 3 ] : 0;
				const int  up      = above[ index ];
				const int  up_left = index >= 3 ? above[ index - 3 ] : 0;
				const auto value   = static_cast< std::uint8_t >( row[ index ] - predicted( filter, left, up, up_left ) );

				// a byte near 256 is a small negative one.
				out[ index ] = value;
				cost += value < 128 ? value : 256 - value;
			}

			return cost;
		}

		// stbi_image_free on scope exit.
		struct stb_pixels_t {
			stbi_uc* m_pixels{ };

			~stb_pixels_t( ) {
				if( m_pixels )
					stbi_image_free( m_pixels );
			}
		};
	}

	std::string encode_png( const std::uint8_t* bgrx, std::int32_t width, std::int32_t height, std::size_t pitch ) {
		if( !bgrx || width <= 0 || height <= 0 )
			return { };

		// a row as RGB, the one above it, and the row through each filter.
		const std::size_t                                       row_bytes = static_cast< std::size_t >( width ) * 3;
		std::vector< std::uint8_t >                             current( row_bytes );
		std::vector< std::uint8_t >                             above( row_bytes, 0 );
		std::array< std::vector< std::uint8_t >, filter_count > filtered;

		for( auto& row : filtered )
			row.resize( row_bytes );

		std::string raw;
		raw.reserve( ( row_bytes + 1 ) * static_cast< std::size_t >( height ) );

		for( std::int32_t y = 0; y < height; ++y ) {
			const std::uint8_t* source = bgrx + static_cast< std::size_t >( y ) * pitch;

			for( std::int32_t x = 0; x < width; ++x ) {
				// BGRX to RGB.
				current[ x * 3 ]     = source[ x * 4 + 2 ];
				current[ x * 3 + 1 ] = source[ x * 4 + 1 ];
				current[ x * 3 + 2 ] = source[ x * 4 ];
			}

			// the filter that leaves the smallest values.
			std::size_t   best      = 0;
			std::uint64_t best_cost = ( std::numeric_limits< std::uint64_t >::max )( );

			for( std::size_t filter = 0; filter < filter_count; ++filter ) {
				const std::uint64_t cost = filter_row( filter, current, above, filtered[ filter ] );
				if( cost < best_cost ) {
					best_cost = cost;
					best      = filter;
				}
			}

			// each row starts with its filter's number.
			raw.push_back( static_cast< char >( best ) );
			raw.append( reinterpret_cast< const char* >( filtered[ best ].data( ) ), row_bytes );
			above.swap( current );
		}

		// 8-bit RGB, deflate, adaptive filters, not interlaced.
		std::string header;
		put_be32( header, static_cast< std::uint32_t >( width ) );
		put_be32( header, static_cast< std::uint32_t >( height ) );
		header += std::string{ '\x08', '\x02', '\x00', '\x00', '\x00' };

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

	bool decode_picture( const std::uint8_t* data, std::size_t size, std::int32_t max_side, image_t& out ) {
		out = { };

		if( !data || size > static_cast< std::size_t >( ( std::numeric_limits< int >::max )( ) ) )
			return false;

		// its size stands at the start of the file.
		const int length   = static_cast< int >( size );
		int       width    = 0;
		int       height   = 0;
		int       channels = 0;

		if( !stbi_info_from_memory( data, length, &width, &height, &channels ) || width > max_side || height > max_side )
			return false;

		// always as RGBA, whatever the file holds.
		const stb_pixels_t pixels{ stbi_load_from_memory( data, length, &width, &height, &channels, 4 ) };
		if( !pixels.m_pixels || width <= 0 || height <= 0 )
			return false;

		// into the caller's own buffer.
		const std::size_t count = static_cast< std::size_t >( width ) * static_cast< std::size_t >( height );
		out.m_width             = width;
		out.m_height            = height;
		out.m_pixels.assign( pixels.m_pixels, pixels.m_pixels + count * 4 );

		return true;
	}

	bool decode_png( const std::uint8_t* data, std::size_t size, image_t& out, bool premultiplied ) {
		out = { };

		if( !png_file( data, size ) || !decode_picture( data, size, max_image_side, out ) )
			return false;

		if( premultiplied )
			premultiply_alpha( out.m_pixels.data( ), out.m_pixels.size( ) / 4 );

		return true;
	}
}
