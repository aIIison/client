#pragma once

#include "address.h"
#include "image.h"
#include "text.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <emmintrin.h>
#include <string>
#include <vector>

// finding the game's code by signatures in IDA's style ("55 8B EC ? ? 83").
namespace p2sr::pattern {

	// one byte of a signature; a wildcard fits any.
	struct pattern_byte_t {
		std::uint8_t m_value{ };
		bool         m_wildcard{ };
	};

	using bytes_t = std::vector< pattern_byte_t >;

	// a signature's bytes; empty when it has anything but hex bytes and question marks.
	inline bytes_t parse( const std::string& signature ) {
		constexpr const char* blanks{ " \t\n\v\f\r" };

		bytes_t     out;
		std::size_t start = signature.find_first_not_of( blanks );

		while( start != std::string::npos ) {
			const std::size_t end   = signature.find_first_of( blanks, start );
			const std::string token = signature.substr( start, end - start );
			start                   = signature.find_first_not_of( blanks, end );

			// a question mark accepts any byte, for the operands the loader relocates.
			if( token == "?" || token == "??" ) {
				out.push_back( { 0, true } );
				continue;
			}

			// everything else is two hex digits.
			std::uint8_t value{ };
			if( !parse_hex( token.data( ), token.size( ), &value, sizeof( value ) ) )
				return { };

			out.push_back( { value, false } );
		}

		return out;
	}

	// the mapped size of a loaded image, from its headers.
	inline size_t image_size( Address module ) noexcept {
		return image::size( module );
	}

	// does the code here fit all of the signature?
	inline bool fits_at( const std::uint8_t* code, const bytes_t& signature ) noexcept {
		for( const pattern_byte_t& expected : signature ) {
			if( !expected.m_wildcard && *code != expected.m_value )
				return false;

			++code;
		}

		return true;
	}

	// two bytes of a signature, to look for in 16 places at once.
	struct byte_pair_t {
		std::size_t  m_first{ };  // where they stand in the signature
		std::size_t  m_last{ };
		std::uint8_t m_first_value{ };
		std::uint8_t m_last_value{ };

		// the 16 places from this code on where both are right: a bit for each, the first place in the lowest.
		unsigned places( const std::uint8_t* code ) const noexcept {
			const __m128i firsts = _mm_loadu_si128( reinterpret_cast< const __m128i* >( code + m_first ) );
			const __m128i lasts  = _mm_loadu_si128( reinterpret_cast< const __m128i* >( code + m_last ) );

			const __m128i first_right = _mm_cmpeq_epi8( firsts, _mm_set1_epi8( static_cast< char >( m_first_value ) ) );
			const __m128i last_right  = _mm_cmpeq_epi8( lasts, _mm_set1_epi8( static_cast< char >( m_last_value ) ) );

			return static_cast< unsigned >( _mm_movemask_epi8( _mm_and_si128( first_right, last_right ) ) );
		}
	};

	// the first and the last byte of the signature that aren't wildcards. it needs one.
	inline byte_pair_t outer_bytes( const bytes_t& signature ) noexcept {
		byte_pair_t out{ };
		out.m_last = signature.size( ) - 1;

		while( signature[ out.m_first ].m_wildcard )
			++out.m_first;

		while( signature[ out.m_last ].m_wildcard )
			--out.m_last;

		out.m_first_value = signature[ out.m_first ].m_value;
		out.m_last_value  = signature[ out.m_last ].m_value;

		return out;
	}

	// the first place in a readable range the signature fits; null for none. the whole signature is compared only where
	// its outer bytes are right: a start looks for hundreds of signatures in modules of many MB.
	inline Address find( Address start, size_t length, const bytes_t& signature ) noexcept {
		if( !start || signature.empty( ) || signature.size( ) > length )
			return { };

		const auto known = []( const pattern_byte_t& expected ) { return !expected.m_wildcard; };
		if( std::none_of( signature.begin( ), signature.end( ), known ) )
			return start;

		constexpr std::size_t at_once{ 16 };

		const auto* const code   = start.as< const std::uint8_t* >( );
		const std::size_t places = length - signature.size( ) + 1;
		const byte_pair_t outer  = outer_bytes( signature );
		std::size_t       place{ };

		for( ; place + at_once <= places; place += at_once ) {
			unsigned right = outer.places( code + place );

			for( std::size_t next = place; right; ++next, right >>= 1 ) {
				if( ( right & 1 ) && fits_at( code + next, signature ) )
					return start.add( next );
			}
		}

		// the last few places, one at a time.
		for( ; place < places; ++place ) {
			if( fits_at( code + place, signature ) )
				return start.add( place );
		}

		return { };
	}

	// the one place in an image the signature fits; null for none, and for more than one, so a weak signature can
	// never select a hook.
	inline Address find_unique( Address module, const std::string& text ) {
		// a PE image is mapped whole; an ELF image only where its segments are, and the gaps between them may be
		// unmapped, so each segment is scanned on its own.
		image::sections_t ranges{ };

		if( image::format( module ) == image::format_t::pe ) {
			ranges.m_sections[ 0 ].m_base = module;
			ranges.m_sections[ 0 ].m_size = image_size( module );
			ranges.m_count                = 1;
		}
		else if( !image::sections( module, ranges ) )
			return { };

		const bytes_t signature = parse( text );
		Address       found{ };

		for( std::size_t index = 0; index < ranges.m_count; ++index ) {
			const Address start  = ranges.m_sections[ index ].m_base;
			const size_t  length = ranges.m_sections[ index ].m_size;

			const Address first = find( start, length, signature );
			if( !first )
				continue;

			// does it fit anywhere else, here or in a range before?
			const Address next      = first.add( 1 );
			const size_t  scanned   = next.as< std::uintptr_t >( ) - start.as< std::uintptr_t >( );
			const size_t  remaining = length - scanned;
			if( found || find( next, remaining, signature ) )
				return { };

			found = first;
		}

		return found;
	}
}
