#include "sha256.h"

#include <filesystem>
#include <fstream>

namespace p2sr {
	namespace {
		// the first 32 bits of the fractional parts of the cube roots of the
		// first 64 primes.
		constexpr std::uint32_t round_constants[ 64 ]{
		    0x428a2f98,
		    0x71374491,
		    0xb5c0fbcf,
		    0xe9b5dba5,
		    0x3956c25b,
		    0x59f111f1,
		    0x923f82a4,
		    0xab1c5ed5,
		    0xd807aa98,
		    0x12835b01,
		    0x243185be,
		    0x550c7dc3,
		    0x72be5d74,
		    0x80deb1fe,
		    0x9bdc06a7,
		    0xc19bf174,
		    0xe49b69c1,
		    0xefbe4786,
		    0x0fc19dc6,
		    0x240ca1cc,
		    0x2de92c6f,
		    0x4a7484aa,
		    0x5cb0a9dc,
		    0x76f988da,
		    0x983e5152,
		    0xa831c66d,
		    0xb00327c8,
		    0xbf597fc7,
		    0xc6e00bf3,
		    0xd5a79147,
		    0x06ca6351,
		    0x14292967,
		    0x27b70a85,
		    0x2e1b2138,
		    0x4d2c6dfc,
		    0x53380d13,
		    0x650a7354,
		    0x766a0abb,
		    0x81c2c92e,
		    0x92722c85,
		    0xa2bfe8a1,
		    0xa81a664b,
		    0xc24b8b70,
		    0xc76c51a3,
		    0xd192e819,
		    0xd6990624,
		    0xf40e3585,
		    0x106aa070,
		    0x19a4c116,
		    0x1e376c08,
		    0x2748774c,
		    0x34b0bcb5,
		    0x391c0cb3,
		    0x4ed8aa4a,
		    0x5b9cca4f,
		    0x682e6ff3,
		    0x748f82ee,
		    0x78a5636f,
		    0x84c87814,
		    0x8cc70208,
		    0x90befffa,
		    0xa4506ceb,
		    0xbef9a3f7,
		    0xc67178f2,
		};

		constexpr std::uint32_t rotate( std::uint32_t value, int bits ) noexcept {
			return value >> bits | value << ( 32 - bits );
		}
	}

	// the first 32 bits of the fractional parts of the square roots of the
	// first 8 primes.
	Sha256::Sha256( ) noexcept
	    : m_state{ 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 } {
	}

	void Sha256::block( const std::uint8_t* bytes ) noexcept {
		std::uint32_t schedule[ 64 ];
		for( int index = 0; index < 16; ++index )
			schedule[ index ] = static_cast< std::uint32_t >( bytes[ index * 4 ] ) << 24 | static_cast< std::uint32_t >( bytes[ index * 4 + 1 ] ) << 16 |
			                    static_cast< std::uint32_t >( bytes[ index * 4 + 2 ] ) << 8 | bytes[ index * 4 + 3 ];
		for( int index = 16; index < 64; ++index ) {
			const std::uint32_t low  = rotate( schedule[ index - 15 ], 7 ) ^ rotate( schedule[ index - 15 ], 18 ) ^ schedule[ index - 15 ] >> 3;
			const std::uint32_t high = rotate( schedule[ index - 2 ], 17 ) ^ rotate( schedule[ index - 2 ], 19 ) ^ schedule[ index - 2 ] >> 10;
			schedule[ index ]        = schedule[ index - 16 ] + low + schedule[ index - 7 ] + high;
		}

		std::uint32_t a = m_state[ 0 ], b = m_state[ 1 ], c = m_state[ 2 ], d = m_state[ 3 ];
		std::uint32_t e = m_state[ 4 ], f = m_state[ 5 ], g = m_state[ 6 ], h = m_state[ 7 ];
		for( int index = 0; index < 64; ++index ) {
			const std::uint32_t first  = h + ( rotate( e, 6 ) ^ rotate( e, 11 ) ^ rotate( e, 25 ) ) + ( ( e & f ) ^ ( ~e & g ) ) + round_constants[ index ] + schedule[ index ];
			const std::uint32_t second = ( rotate( a, 2 ) ^ rotate( a, 13 ) ^ rotate( a, 22 ) ) + ( ( a & b ) ^ ( a & c ) ^ ( b & c ) );
			h                          = g;
			g                          = f;
			f                          = e;
			e                          = d + first;
			d                          = c;
			c                          = b;
			b                          = a;
			a                          = first + second;
		}
		m_state[ 0 ] += a;
		m_state[ 1 ] += b;
		m_state[ 2 ] += c;
		m_state[ 3 ] += d;
		m_state[ 4 ] += e;
		m_state[ 5 ] += f;
		m_state[ 6 ] += g;
		m_state[ 7 ] += h;
	}

	void Sha256::update( const void* data, std::size_t size ) noexcept {
		const auto* bytes = static_cast< const std::uint8_t* >( data );
		m_length += size;
		while( size > 0 ) {
			// whole blocks straight from the input when nothing is buffered.
			if( m_buffered == 0 && size >= m_buffer.size( ) ) {
				block( bytes );
				bytes += m_buffer.size( );
				size -= m_buffer.size( );
				continue;
			}

			const std::size_t count = size < m_buffer.size( ) - m_buffered ? size : m_buffer.size( ) - m_buffered;
			for( std::size_t index = 0; index < count; ++index )
				m_buffer[ m_buffered + index ] = bytes[ index ];
			m_buffered += count;
			bytes += count;
			size -= count;
			if( m_buffered == m_buffer.size( ) ) {
				block( m_buffer.data( ) );
				m_buffered = 0;
			}
		}
	}

	sha256_t Sha256::finish( ) noexcept {
		// a one bit, zeros up to 56 bytes into a block, then the length in
		// bits, big-endian.
		const std::uint64_t bits = m_length * 8;
		const std::uint8_t  one  = 0x80;
		const std::uint8_t  zero = 0;
		update( &one, 1 );
		while( m_buffered != 56 )
			update( &zero, 1 );
		std::uint8_t length[ 8 ];
		for( int index = 0; index < 8; ++index )
			length[ index ] = static_cast< std::uint8_t >( bits >> ( 56 - index * 8 ) );
		update( length, sizeof( length ) );

		sha256_t digest{ };
		for( std::size_t index = 0; index < digest.size( ); ++index )
			digest[ index ] = static_cast< std::uint8_t >( m_state[ index / 4 ] >> ( 24 - index % 4 * 8 ) );

		return digest;
	}

	sha256_t sha256( const void* data, std::size_t size ) noexcept {
		Sha256 hash;
		hash.update( data, size );
		return hash.finish( );
	}

	bool file_sha256( const std::string& path, sha256_t& digest ) {
		digest = { };
		std::ifstream file{ std::filesystem::u8path( path ), std::ios::binary };
		if( !file )
			return false;

		Sha256 hash;
		char   buffer[ 64 * 1024 ];
		while( file ) {
			file.read( buffer, sizeof( buffer ) );
			const auto count = file.gcount( );
			if( count > 0 )
				hash.update( buffer, static_cast< std::size_t >( count ) );
		}
		if( file.bad( ) )
			return false;

		digest = hash.finish( );
		return true;
	}
}
