#pragma once

#include "address.h"
#include "image.h"
#include "text.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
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

	// the first place in a readable range the signature fits; null for none.
	inline Address find( Address start, size_t length, const bytes_t& signature ) noexcept {
		if( !start || !length )
			return { };

		if( signature.empty( ) || signature.size( ) > length )
			return { };

		// does this byte fit its place in the signature?
		const auto fits = []( std::uint8_t value, const pattern_byte_t& expected ) {
			return expected.m_wildcard || value == expected.m_value;
		};

		// wildcards at the start fit everywhere, so the search is for what comes after them.
		std::size_t open{ };
		while( open < signature.size( ) && signature[ open ].m_wildcard )
			++open;

		auto*       begin = start.as< std::uint8_t* >( ) + open;
		auto*       end   = start.as< std::uint8_t* >( ) + length;
		auto* const found = std::search( begin, end, signature.begin( ) + open, signature.end( ), fits );

		return found == end ? Address{ } : Address{ found - open };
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
