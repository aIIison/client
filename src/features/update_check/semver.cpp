#include "semver.h"

#include "text.h"

#include <vector>

namespace p2sr::update_check {
	namespace {
		// the most digits that always fit a number.
		constexpr std::size_t max_digits{ 9 };

		bool all_digits( const std::string& text ) {
			for( const char character : text ) {
				if( !decimal_digit( character ) )
					return false;
			}

			return !text.empty( );
		}

		// digits only, no leading zero but "0" itself, and no overflow.
		bool parse_number( const std::string& text, std::uint32_t& out ) {
			const bool leading_zero = text.size( ) > 1 && text[ 0 ] == '0';
			if( !all_digits( text ) || text.size( ) > max_digits || leading_zero )
				return false;

			out = 0;

			for( const char character : text )
				out = out * 10 + static_cast< std::uint32_t >( character - '0' );

			return true;
		}

		// text split at '.'; empty parts are kept, so "1..2" shows as bad.
		std::vector< std::string > split_dots( const std::string& text ) {
			std::vector< std::string > parts;
			std::size_t                start = 0;

			for( ;; ) {
				// the last part goes to the end.
				const std::size_t dot = text.find( '.', start );
				if( dot == std::string::npos ) {
					parts.push_back( text.substr( start ) );
					return parts;
				}

				// a part before the next dot.
				parts.push_back( text.substr( start, dot - start ) );
				start = dot + 1;
			}
		}

		// a pre-release: parts of letters, digits and '-', none of them empty.
		bool valid_pre( const std::string& pre ) {
			for( const std::string& part : split_dots( pre ) ) {
				if( part.empty( ) )
					return false;

				for( const char character : part ) {
					if( !letter_or_digit( character ) && character != '-' )
						return false;
				}
			}

			return true;
		}

		template < typename value_t >
		int compare( const value_t& a, const value_t& b ) {
			if( a == b )
				return 0;

			return a < b ? -1 : 1;
		}

		// one pre-release part, semver 11.4.4: digits compare as numbers and come before letters, letters compare
		// as ASCII.
		int compare_part( const std::string& a, const std::string& b ) {
			const bool a_number = all_digits( a );
			const bool b_number = all_digits( b );

			if( a_number != b_number )
				return a_number ? -1 : 1;

			// the longer number is the larger one.
			if( a_number && a.size( ) != b.size( ) )
				return compare( a.size( ), b.size( ) );

			return compare( a, b );
		}

		int compare_pre( const std::string& a, const std::string& b ) {
			// a release is newer than any of its pre-releases.
			if( a.empty( ) || b.empty( ) )
				return compare( a.empty( ), b.empty( ) );

			// the first part that differs says it.
			const std::vector< std::string > a_parts = split_dots( a );
			const std::vector< std::string > b_parts = split_dots( b );

			for( std::size_t index = 0; index < a_parts.size( ) && index < b_parts.size( ); ++index ) {
				const int order = compare_part( a_parts[ index ], b_parts[ index ] );
				if( order != 0 )
					return order;
			}

			// all the same so far: the one with more parts is newer.
			return compare( a_parts.size( ), b_parts.size( ) );
		}
	}

	bool parse_version( const char* text, version_t& out ) {
		out = { };

		if( !text )
			return false;

		// without the leading v and the build metadata.
		const bool  prefixed = text[ 0 ] == 'v' || text[ 0 ] == 'V';
		std::string rest{ prefixed ? text + 1 : text };
		rest = rest.substr( 0, rest.find( '+' ) );

		// the pre-release after the '-'.
		const std::size_t dash = rest.find( '-' );
		if( dash != std::string::npos ) {
			out.m_pre = rest.substr( dash + 1 );
			rest      = rest.substr( 0, dash );

			if( !valid_pre( out.m_pre ) )
				return false;
		}

		// and the three numbers.
		const std::vector< std::string > core = split_dots( rest );
		if( core.size( ) != 3 )
			return false;

		return parse_number( core[ 0 ], out.m_major ) && parse_number( core[ 1 ], out.m_minor ) &&
		       parse_number( core[ 2 ], out.m_patch );
	}

	int compare_versions( const version_t& a, const version_t& b ) {
		if( a.m_major != b.m_major )
			return compare( a.m_major, b.m_major );

		if( a.m_minor != b.m_minor )
			return compare( a.m_minor, b.m_minor );

		if( a.m_patch != b.m_patch )
			return compare( a.m_patch, b.m_patch );

		return compare_pre( a.m_pre, b.m_pre );
	}

	bool dev_build( const char* version ) {
		version_t parsed;
		if( !parse_version( version, parsed ) )
			return true;

		return parsed.m_major == 0 && parsed.m_minor == 0 && parsed.m_patch == 0;
	}

	bool newer_version( const char* a, const char* b ) {
		version_t first;
		version_t second;
		if( !parse_version( a, first ) || !parse_version( b, second ) )
			return false;

		return compare_versions( first, second ) > 0;
	}
}
