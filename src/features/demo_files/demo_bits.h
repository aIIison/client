#pragma once

#include "coordsize.h"
#include "game_state.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

// a packet's messages, read bit by bit, lowest first, and the game's packed numbers in them (docs/re/coop.md, "A
// partner's pings, countdowns and taunts in its demo"); for the files in this folder only. past the end everything
// reads as zero and over( ) says so.
namespace p2sr::demos {
	struct message_bits_t {
		// -- where the reading is --

		// did it run past the end?
		bool over( ) const noexcept {
			return m_at > m_bits;
		}

		std::size_t left( ) const noexcept {
			return m_at < m_bits ? m_bits - m_at : 0;
		}

		void skip( std::size_t count ) noexcept {
			m_at += count;
		}

		// -- plain values --

		// count bits, up to 32.
		std::uint32_t read( std::size_t count ) noexcept {
			std::uint32_t value{ };
			std::size_t   done{ };

			while( done < count ) {
				// past the end the rest stays zero, but still counts as read.
				if( m_at >= m_bits ) {
					m_at += count - done;
					break;
				}

				// as many bits as this byte, the value and the data still have.
				const std::size_t shift  = m_at % 8;
				const std::size_t wanted = std::min( count - done, m_bits - m_at );
				const std::size_t take   = std::min( 8 - shift, wanted );

				// put them above the bits read so far.
				const std::uint32_t mask = ( 1u << take ) - 1u;
				const std::uint32_t part = m_bytes[ m_at / 8 ] >> shift & mask;
				value |= part << done;

				m_at += take;
				done += take;
			}

			return value;
		}

		bool bit( ) noexcept {
			return read( 1 ) != 0;
		}

		std::int32_t read_signed( std::size_t count ) noexcept {
			const std::uint32_t value = read( count );

			// is it positive, or already as wide as the result?
			if( count == 0 || count >= 32 || ( value >> ( count - 1 ) & 1u ) == 0 )
				return static_cast< std::int32_t >( value );

			// a negative one has ones above its own bits.
			return static_cast< std::int32_t >( value | ~( ( 1u << count ) - 1u ) );
		}

		float read_float( ) noexcept {
			const std::uint32_t bits = read( 32 );

			float value{ };
			std::memcpy( &value, &bits, sizeof( value ) );

			return value;
		}

		// a nul-terminated string into out (cut to fit); the whole string is read.
		void read_string( char* out, std::size_t size ) noexcept {
			std::size_t length{ };

			for( ;; ) {
				const auto letter = static_cast< char >( read( 8 ) );

				if( letter == '\0' || over( ) )
					break;

				if( length + 1 < size )
					out[ length++ ] = letter;
			}

			if( size > 0 )
				out[ length ] = '\0';
		}

		void skip_string( ) noexcept {
			while( read( 8 ) != 0 && !over( ) ) {
			}
		}

		// -- the game's packed numbers --

		// an entity index step: 4 bits, then 0, 4, 8 or 28 more.
		std::uint32_t read_index_step( ) noexcept {
			std::uint32_t value = read( 6 );

			// the two bits above the first four say how many more there are.
			switch( value & 48u ) {
			case 16:
				value = ( value & 15u ) | read( 4 ) << 4;
				break;

			case 32:
				value = ( value & 15u ) | read( 8 ) << 4;
				break;

			case 48:
				value = ( value & 15u ) | read( 28 ) << 4;
				break;

			default:
				break;
			}

			return value;
		}

		// a world coordinate, each part only when not zero.
		float read_coord( ) noexcept {
			// which parts were sent?
			const bool whole = bit( );
			const bool part  = bit( );

			if( !whole && !part )
				return 0.0f;

			// the sign, then those parts.
			const bool  negative = bit( );
			const float integer  = whole ? static_cast< float >( read( sdk::COORD_INTEGER_BITS ) + 1 ) : 0.0f;
			const float fraction = part ? read_fraction( false ) : 0.0f;

			return negative ? -( integer + fraction ) : integer + fraction;
		}

		// the multiplayer coordinate: a shorter integer in the world's middle.
		float read_coord_mp( bool integral, bool low ) noexcept {
			const bool        middle = bit( );
			const bool        whole  = bit( );
			const std::size_t bits   = middle ? sdk::COORD_INTEGER_BITS_MP : sdk::COORD_INTEGER_BITS;

			// a zero without a fraction has no sign either.
			if( integral && !whole )
				return 0.0f;

			// the sign, the integer when it isn't zero, then the fraction.
			const bool negative = bit( );
			float      value    = whole ? static_cast< float >( read( bits ) + 1 ) : 0.0f;

			if( !integral )
				value += read_fraction( low );

			return negative ? -value : value;
		}

		// a coordinate in its cell.
		float read_cell( std::size_t bits, bool integral, bool low ) noexcept {
			const float integer = static_cast< float >( read( bits ) );

			if( integral )
				return integer;

			return integer + read_fraction( low );
		}

		// a coordinate's fraction.
		float read_fraction( bool low ) noexcept {
			const std::size_t bits  = low ? sdk::COORD_FRACTIONAL_BITS_MP_LOWPRECISION : sdk::COORD_FRACTIONAL_BITS;
			const int         steps = low ? sdk::COORD_DENOMINATOR_LOWPRECISION : sdk::COORD_DENOMINATOR;

			return static_cast< float >( read( bits ) ) / static_cast< float >( steps );
		}

		// a unit vector's part, after its sign.
		float read_normal( ) noexcept {
			const bool  negative = bit( );
			const float value    = static_cast< float >( read( sdk::NORMAL_FRACTIONAL_BITS ) ) /
			                    static_cast< float >( sdk::NORMAL_DENOMINATOR );

			return negative ? -value : value;
		}

		// -- vectors --

		vector_t read_coord_vector( ) noexcept {
			// which parts were sent?
			const bool x = bit( );
			const bool y = bit( );
			const bool z = bit( );

			// then those parts.
			vector_t value{ };
			value.m_x = x ? read_coord( ) : 0.0f;
			value.m_y = y ? read_coord( ) : 0.0f;
			value.m_z = z ? read_coord( ) : 0.0f;

			return value;
		}

		// a unit vector: x and y when not zero, then z's sign.
		vector_t read_normal_vector( ) noexcept {
			const bool x = bit( );
			const bool y = bit( );

			vector_t value{ };
			value.m_x = x ? read_normal( ) : 0.0f;
			value.m_y = y ? read_normal( ) : 0.0f;

			// z is what is left of the length of one.
			value.m_z = read_normal_z( value.m_x, value.m_y );

			return value;
		}

		// a unit vector's z, of which only the sign is sent.
		float read_normal_z( float x, float y ) noexcept {
			const bool  negative = bit( );
			const float square   = x * x + y * y;
			const float z        = square < 1.0f ? std::sqrt( 1.0f - square ) : 0.0f;

			return negative ? -z : z;
		}

		// -- the data --

		const std::uint8_t* m_bytes;
		std::size_t         m_bits;  // where it ends
		std::size_t         m_at;    // the next bit to read
	};
}
