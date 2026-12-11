#include "semver.h"

#include <vector>

namespace p2sr::update_check {
	namespace {
		// digits only, no leading zero but "0" itself, and no overflow.
		bool parse_number( const std::string& text, std::uint32_t& out ) {
			if( text.empty( ) || text.size( ) > 9 || ( text.size( ) > 1 && text[ 0 ] == '0' ) )
				return false;
			out = 0;
			for( const char character : text ) {
				if( character < '0' || character > '9' )
					return false;
				out = out * 10 + static_cast< std::uint32_t >( character - '0' );
			}

			return true;
		}

		bool all_digits( const std::string& text ) {
			if( text.empty( ) )
				return false;
			for( const char character : text ) {
				if( character < '0' || character > '9' )
					return false;
			}

			return true;
		}

		// text split at '.'; empty parts are kept, so "1..2" shows as bad.
		std::vector< std::string > split_dots( const std::string& text ) {
			std::vector< std::string > parts;
			std::size_t                start = 0;
			for( ;; ) {
				const std::size_t dot = text.find( '.', start );
				parts.push_back( text.substr( start, dot == std::string::npos ? std::string::npos : dot - start ) );
				if( dot == std::string::npos )
					return parts;
				start = dot + 1;
			}
		}

		// one pre-release part, semver 11.4.4: digits compare as numbers and
		// come before letters, letters compare as ASCII.
		int compare_part( const std::string& a, const std::string& b ) {
			const bool a_number = all_digits( a ), b_number = all_digits( b );
			if( a_number && b_number ) {
				if( a.size( ) != b.size( ) )
					return a.size( ) < b.size( ) ? -1 : 1;
				return a.compare( b ) < 0 ? -1 : a.compare( b ) > 0 ? 1
				                                                    : 0;
			}
			if( a_number != b_number )
				return a_number ? -1 : 1;

			return a.compare( b ) < 0 ? -1 : a.compare( b ) > 0 ? 1
			                                                    : 0;
		}
	}

	bool parse_version( const char* text, version_t& out ) {
		out = { };
		if( !text )
			return false;

		std::string rest{ text[ 0 ] == 'v' || text[ 0 ] == 'V' ? text + 1 : text };
		rest                   = rest.substr( 0, rest.find( '+' ) );
		const std::size_t dash = rest.find( '-' );
		if( dash != std::string::npos ) {
			out.m_pre = rest.substr( dash + 1 );
			rest      = rest.substr( 0, dash );
			for( const std::string& part : split_dots( out.m_pre ) ) {
				if( part.empty( ) )
					return false;
				for( const char character : part ) {
					const bool plain = ( character >= '0' && character <= '9' ) || ( character >= 'a' && character <= 'z' ) || ( character >= 'A' && character <= 'Z' ) || character == '-';
					if( !plain )
						return false;
				}
			}
		}

		const std::vector< std::string > core = split_dots( rest );

		return core.size( ) == 3 && parse_number( core[ 0 ], out.m_major ) && parse_number( core[ 1 ], out.m_minor ) && parse_number( core[ 2 ], out.m_patch );
	}

	int compare_versions( const version_t& a, const version_t& b ) {
		if( a.m_major != b.m_major )
			return a.m_major < b.m_major ? -1 : 1;
		if( a.m_minor != b.m_minor )
			return a.m_minor < b.m_minor ? -1 : 1;
		if( a.m_patch != b.m_patch )
			return a.m_patch < b.m_patch ? -1 : 1;

		// a release is newer than any of its pre-releases.
		if( a.m_pre.empty( ) || b.m_pre.empty( ) )
			return a.m_pre.empty( ) == b.m_pre.empty( ) ? 0 : a.m_pre.empty( ) ? 1
			                                                                   : -1;

		const std::vector< std::string > a_parts = split_dots( a.m_pre ), b_parts = split_dots( b.m_pre );
		for( std::size_t index = 0; index < a_parts.size( ) && index < b_parts.size( ); ++index ) {
			if( const int order = compare_part( a_parts[ index ], b_parts[ index ] ) )
				return order;
		}
		if( a_parts.size( ) != b_parts.size( ) )
			return a_parts.size( ) < b_parts.size( ) ? -1 : 1;

		return 0;
	}

	bool is_dev_build( const char* version ) {
		version_t parsed;

		return !parse_version( version, parsed ) || ( parsed.m_major == 0 && parsed.m_minor == 0 && parsed.m_patch == 0 );
	}

	bool newer_version( const char* a, const char* b ) {
		version_t first, second;

		return parse_version( a, first ) && parse_version( b, second ) && compare_versions( first, second ) > 0;
	}
}
