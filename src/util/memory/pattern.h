#pragma once

#include "address.h"
#include "image.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace p2sr::pattern {

	// stores one readable byte constraint from an IDA-style signature.
	struct pattern_byte_t {
		std::uint8_t m_value{ };
		bool         m_wildcard{ };
	};

	using bytes_t = std::vector< pattern_byte_t >;

	// convert a readable ida-style signature once before scanning.
	inline bytes_t parse( const std::string& signature ) {
		bytes_t           out;
		std::stringstream stream{ signature };
		std::string       token;

		while( stream >> token ) {
			// a question mark accepts any byte, including relocated operands.
			if( token == "?" || token == "??" ) {
				out.push_back( { 0, true } );
				continue;
			}

			// every fixed token must contain two hexadecimal digits.
			if( token.size( ) != 2 || !std::isxdigit( static_cast< unsigned char >( token[ 0 ] ) ) ||
			    !std::isxdigit( static_cast< unsigned char >( token[ 1 ] ) ) )
				return { };

			out.push_back( { static_cast< std::uint8_t >( std::strtoul( token.c_str( ), nullptr, 16 ) ), false } );
		}

		return out;
	}

	// return the mapped size recorded by a loaded pe or elf image.
	inline size_t image_size( Address module ) noexcept {
		return image::size( module );
	}

	// find the first signature inside a validated memory range.
	inline Address find( Address start, size_t length, const bytes_t& signature ) noexcept {
		if( !start || !length || signature.empty( ) || signature.size( ) > length )
			return { };

		auto* begin = start.as< std::uint8_t* >( );
		auto* end   = begin + length;
		auto  found = std::search( begin, end, signature.begin( ), signature.end( ),
		                           []( std::uint8_t value, const pattern_byte_t& expected ) {
                                      return expected.m_wildcard || value == expected.m_value;
                                  } );

		return found == end ? Address{ } : Address{ found };
	}

	// require exactly one match so a weak signature can never select a hook.
	inline Address find_unique( Address module, const std::string& text ) {
		// scanning the mapped image accounts for loader relocations wildcarded above.
		// a pe image is mapped whole; an elf image only where its segments are,
		// and the gaps between them may be unmapped, so each segment is scanned
		// on its own.
		image::sections_t ranges{ };

		if( image::format( module ) == image::format_t::pe ) {
			ranges.m_sections[ 0 ].m_base = module;
			ranges.m_sections[ 0 ].m_size = image_size( module );
			ranges.m_count                = 1;
		}
		else if( !image::sections( module, ranges ) ) {
			return { };
		}

		const bytes_t signature = parse( text );
		Address       found{ };

		for( std::size_t index = 0; index < ranges.m_count; ++index ) {
			const Address start  = ranges.m_sections[ index ].m_base;
			const size_t  length = ranges.m_sections[ index ].m_size;

			const Address first = find( start, length, signature );
			if( !first )
				continue;

			// a second match makes the signature ambiguous and therefore unusable.
			const Address next = first.add( 1 );

			const size_t remaining =
			    length - static_cast< size_t >( next.as< std::uintptr_t >( ) - start.as< std::uintptr_t >( ) );
			if( found || find( next, remaining, signature ) )
				return { };

			found = first;
		}

		return found;
	}

}
