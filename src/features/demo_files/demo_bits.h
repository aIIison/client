#pragma once

#include "game_state.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

// a packet's messages, read bit by bit, lowest first, and the game's packed
// numbers in them (docs/re/coop.md, "Reading a coop demo's messages"); for
// the files in this folder only. past the end everything reads as zero and
// over( ) says so.
namespace p2sr::demos {
	struct message_bits_t {
		const std::uint8_t* m_bytes;
		std::size_t         m_bits;
		std::size_t         m_at;

		bool over( ) const noexcept {
			return m_at > m_bits;
		}

		std::size_t left( ) const noexcept {
			return m_at < m_bits ? m_bits - m_at : 0;
		}

		void skip( std::size_t count ) noexcept {
			m_at += count;
		}

		// count bits, up to 32.
		std::uint32_t read( std::size_t count ) noexcept {
			std::uint32_t value{ };
			std::size_t   done{ };
			while( done < count ) {
				if( m_at >= m_bits ) {
					m_at += count - done;
					break;
				}
				const std::size_t shift = m_at % 8;
				std::size_t       take  = 8 - shift;
				take                    = take < count - done ? take : count - done;
				take                    = take < m_bits - m_at ? take : m_bits - m_at;
				value |= static_cast< std::uint32_t >( m_bytes[ m_at / 8 ] >> shift & ( ( 1u << take ) - 1u ) ) << done;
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
			if( count == 0 || count >= 32 || ( value >> ( count - 1 ) & 1u ) == 0 )
				return static_cast< std::int32_t >( value );
			return static_cast< std::int32_t >( value | ~( ( 1u << count ) - 1u ) );
		}

		float read_float( ) noexcept {
			const std::uint32_t bits = read( 32 );
			float               value{ };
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

		// an entity index step: 4 bits, then 0, 4, 8 or 28 more.
		std::uint32_t read_index_step( ) noexcept {
			std::uint32_t value = read( 6 );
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

		// a world coordinate: 14 integer and 5 fraction bits, each part only when not zero.
		float read_coord( ) noexcept {
			const bool whole = bit( ), part = bit( );
			if( !whole && !part )
				return 0.0f;

			const bool  negative = bit( );
			const float integer  = whole ? static_cast< float >( read( 14 ) + 1 ) : 0.0f;
			const float fraction = part ? static_cast< float >( read( 5 ) ) / 32.0f : 0.0f;
			return negative ? -( integer + fraction ) : integer + fraction;
		}

		// the multiplayer coordinate: 11 integer bits in the world's middle, else 14.
		float read_coord_mp( bool integral, bool low ) noexcept {
			const bool middle = bit( );
			const bool whole  = bit( );
			bool       negative{ };
			float      value{ };
			if( integral ) {
				if( whole ) {
					negative = bit( );
					value    = static_cast< float >( read( middle ? 11 : 14 ) + 1 );
				}
			} else {
				negative             = bit( );
				const float integer  = whole ? static_cast< float >( read( middle ? 11 : 14 ) + 1 ) : 0.0f;
				const float fraction = static_cast< float >( read( low ? 3 : 5 ) ) / ( low ? 8.0f : 32.0f );
				value                = integer + fraction;
			}
			return negative ? -value : value;
		}

		float read_cell( std::size_t bits, bool integral, bool low ) noexcept {
			const float integer = static_cast< float >( read( bits ) );
			if( integral )
				return integer;
			return integer + static_cast< float >( read( low ? 3 : 5 ) ) / ( low ? 8.0f : 32.0f );
		}

		// a unit vector's part: a sign and 11 bits.
		float read_normal( ) noexcept {
			const bool  negative = bit( );
			const float value    = static_cast< float >( read( 11 ) ) / 2047.0f;
			return negative ? -value : value;
		}

		vector_t read_coord_vector( ) noexcept {
			const bool x = bit( ), y = bit( ), z = bit( );
			vector_t   value{ };
			value.m_x = x ? read_coord( ) : 0.0f;
			value.m_y = y ? read_coord( ) : 0.0f;
			value.m_z = z ? read_coord( ) : 0.0f;
			return value;
		}

		// a unit vector: x and y when not zero, then z's sign.
		vector_t read_normal_vector( ) noexcept {
			const bool x = bit( ), y = bit( );
			vector_t   value{ };
			value.m_x            = x ? read_normal( ) : 0.0f;
			value.m_y            = y ? read_normal( ) : 0.0f;
			const bool  negative = bit( );
			const float square   = value.m_x * value.m_x + value.m_y * value.m_y;
			value.m_z            = square < 1.0f ? std::sqrt( 1.0f - square ) : 0.0f;
			if( negative )
				value.m_z = -value.m_z;
			return value;
		}
	};
}
