#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// reading, writing and turning the bytes of a number.
namespace p2sr {
	// value with its bits turned right: the ones that fall out come back in at the top.
	constexpr std::uint32_t rotate_right( std::uint32_t value, int bits ) noexcept {
		return ( value >> bits ) | ( value << ( 32 - bits ) );
	}

	// -- the lowest byte first, whatever the CPU --

	inline std::uint32_t read_u32( const void* data ) noexcept {
		const auto* bytes = static_cast< const std::uint8_t* >( data );

		return std::uint32_t{ bytes[ 0 ] } | std::uint32_t{ bytes[ 1 ] } << 8 | std::uint32_t{ bytes[ 2 ] } << 16 |
		       std::uint32_t{ bytes[ 3 ] } << 24;
	}

	// the caller checks that at + 2 or at + 4 fits.
	inline std::uint32_t u16_at( const std::string& data, std::size_t at ) noexcept {
		const auto* bytes = reinterpret_cast< const std::uint8_t* >( data.data( ) ) + at;

		return std::uint32_t{ bytes[ 0 ] } | std::uint32_t{ bytes[ 1 ] } << 8;
	}

	inline std::uint32_t u32_at( const std::string& data, std::size_t at ) noexcept {
		return read_u32( data.data( ) + at );
	}

	inline void put_u32( void* out, std::uint32_t value ) noexcept {
		auto* bytes = static_cast< std::uint8_t* >( out );

		for( int shift = 0; shift < 32; shift += 8 )
			*bytes++ = static_cast< std::uint8_t >( value >> shift );
	}

	inline void put_u32( std::string& out, std::uint32_t value ) {
		char bytes[ 4 ];
		put_u32( bytes, value );
		out.append( bytes, sizeof( bytes ) );
	}

	// -- the highest byte first, as PNG, zlib and QOI write them --

	template < typename bytes_t >
	void put_be32( bytes_t& out, std::uint32_t value ) {
		for( int shift = 24; shift >= 0; shift -= 8 )
			out.push_back( static_cast< typename bytes_t::value_type >( value >> shift & 0xFFu ) );
	}
}
