#pragma once

#include <algorithm>
#include <cerrno>
#include <clocale>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

// the text helpers every area shares. header-only, so the boot executable, which doesn't link the core library,
// uses them too. text is UTF-8; case rules are ASCII only and never touch the bytes of other characters.
namespace p2sr {
	// -- UTF-8 --

	// a byte of a UTF-8 character after its first one.
	inline bool continuation( char byte ) noexcept {
		return ( static_cast< unsigned char >( byte ) & 0xC0 ) == 0x80;
	}

	// how many bytes the UTF-8 character starting with lead takes.
	inline std::size_t character_size( char lead ) noexcept {
		const auto byte = static_cast< unsigned char >( lead );
		if( byte >= 0xF0 )
			return 4;

		if( byte >= 0xE0 )
			return 3;

		return byte >= 0xC0 ? 2 : 1;
	}

	// how much of text's first length bytes to keep, so a cut there leaves whole characters.
	inline std::size_t whole_length( const char* text, std::size_t length ) noexcept {
		while( length > 0 && continuation( text[ length ] ) )
			--length;

		return length;
	}

	// copies length bytes of text into out, which holds capacity bytes with the terminator, cutting at a whole
	// UTF-8 character when it doesn't fit.
	inline void copy_text( char* out, std::size_t capacity, const char* text, std::size_t length ) noexcept {
		if( !out || capacity == 0 )
			return;

		if( !text )
			length = 0;

		// too long: go back to where a character starts.
		if( length >= capacity )
			length = whole_length( text, capacity - 1 );

		if( length > 0 )
			std::memcpy( out, text, length );

		out[ length ] = '\0';
	}

	inline void copy_text( char* out, std::size_t capacity, const char* text ) noexcept {
		copy_text( out, capacity, text, text ? std::strlen( text ) : 0 );
	}

	inline void copy_text( char* out, std::size_t capacity, const std::string& text ) noexcept {
		copy_text( out, capacity, text.data( ), text.size( ) );
	}

	template < std::size_t size >
	void copy_text( char ( &out )[ size ], const char* text ) noexcept {
		copy_text( out, size, text );
	}

	template < std::size_t size >
	void copy_text( char ( &out )[ size ], const std::string& text ) noexcept {
		copy_text( out, size, text );
	}

	// the next character of UTF-8 text, moving at past it; 0 at the end, 0xFFFD for broken bytes.
	inline std::uint32_t next_character( const unsigned char*& at ) noexcept {
		const std::uint32_t lead = *at;
		if( lead == 0 )
			return 0;

		// plain ASCII is one byte.
		++at;
		if( lead < 0x80 )
			return lead;

		// the lead byte says how many follow, and holds the first bits.
		int           trail{ };
		std::uint32_t value{ };

		if( ( lead & 0xE0 ) == 0xC0 ) {
			trail = 1;
			value = lead & 0x1F;
		}
		else if( ( lead & 0xF0 ) == 0xE0 ) {
			trail = 2;
			value = lead & 0x0F;
		}
		else if( ( lead & 0xF8 ) == 0xF0 ) {
			trail = 3;
			value = lead & 0x07;
		}
		else
			return 0xFFFD;

		// each one that follows adds six bits.
		for( ; trail > 0; --trail ) {
			if( ( *at & 0xC0 ) != 0x80 )
				return 0xFFFD;

			value = ( value << 6 ) | ( *at++ & 0x3F );
		}

		return value;
	}

	// adds a code point to out as one to four bytes; one past Unicode's end adds nothing.
	inline void append_utf8( std::string& out, std::uint32_t code_point ) {
		if( code_point >= 0x110000 )
			return;

		// ASCII is one byte.
		if( code_point < 0x80 ) {
			out += static_cast< char >( code_point );
			return;
		}

		// the lead byte says how many follow, and holds the first bits.
		int trail{ };

		if( code_point < 0x800 ) {
			trail = 1;
			out += static_cast< char >( 0xC0 | ( code_point >> 6 ) );
		}
		else if( code_point < 0x10000 ) {
			trail = 2;
			out += static_cast< char >( 0xE0 | ( code_point >> 12 ) );
		}
		else {
			trail = 3;
			out += static_cast< char >( 0xF0 | ( code_point >> 18 ) );
		}

		// each one that follows holds six more.
		while( trail-- > 0 )
			out += static_cast< char >( 0x80 | ( ( code_point >> ( trail * 6 ) ) & 0x3F ) );
	}

	// -- texts that stay --

	// a copy of text that lives for the whole process, for the pointers a Config keeps (setting names, labels),
	// which may outlive their owner.
	inline const char* keep_text( const std::string& text ) {
		static std::mutex                mutex;
		static std::deque< std::string > strings;
		const std::lock_guard            lock{ mutex };
		strings.push_back( text );

		return strings.back( ).c_str( );
	}

	// -- paths --

	// the part of a path before its last '/' or '\'; empty without one.
	inline std::string folder_of( const std::string& path ) {
		const std::size_t separator = path.find_last_of( "\\/" );
		if( separator == std::string::npos )
			return { };

		return path.substr( 0, separator );
	}

	// the part of a path after its last '/' or '\', as a pointer into it; the whole path without one. the game names a
	// workshop map like a path ("workshop/<number>/<file>"), so this is the map's file.
	inline const char* without_folders( const char* path ) noexcept {
		const char* name = path;

		for( ; *path; ++path ) {
			if( *path == '/' || *path == '\\' )
				name = path + 1;
		}

		return name;
	}

	// the same as a text of its own.
	inline std::string base_name( const std::string& path ) {
		return without_folders( path.c_str( ) );
	}

	// a path with '/' between its parts, whatever it had.
	inline std::string forward_slashes( std::string path ) {
		std::replace( path.begin( ), path.end( ), '\\', '/' );

		return path;
	}

	// -- characters --

	inline bool decimal_digit( char character ) noexcept {
		return character >= '0' && character <= '9';
	}

	// an ASCII letter or digit.
	inline bool letter_or_digit( char character ) noexcept {
		const bool lower = character >= 'a' && character <= 'z';
		const bool upper = character >= 'A' && character <= 'Z';

		return lower || upper || decimal_digit( character );
	}

	// a space, a tab or a line break.
	inline bool blank( char character ) noexcept {
		return character == ' ' || character == '\t' || character == '\r' || character == '\n';
	}

	// an ASCII control character, tabs and line breaks included.
	inline bool control_character( char character ) noexcept {
		return static_cast< unsigned char >( character ) < 0x20 || character == 0x7F;
	}

	// digits and nothing else; an empty text isn't a number.
	inline bool all_digits( std::string_view text ) noexcept {
		return !text.empty( ) && std::all_of( text.begin( ), text.end( ), decimal_digit );
	}

	// what a hex digit (either case) stands for; -1 for any other character.
	inline int hex_value( char character ) noexcept {
		if( decimal_digit( character ) )
			return character - '0';

		if( character >= 'a' && character <= 'f' )
			return character - 'a' + 10;

		if( character >= 'A' && character <= 'F' )
			return character - 'A' + 10;

		return -1;
	}

	// -- comparing --

	inline char lowercase( char value ) noexcept {
		return value >= 'A' && value <= 'Z' ? static_cast< char >( value - 'A' + 'a' ) : value;
	}

	inline char uppercase( char value ) noexcept {
		return value >= 'a' && value <= 'z' ? static_cast< char >( value - 'a' + 'A' ) : value;
	}

	// ASCII letters folded; other bytes as they are.
	inline std::string lowercase( std::string text ) {
		for( char& value : text )
			value = lowercase( value );

		return text;
	}

	inline bool equal_without_case( const char* left, const char* right ) noexcept {
		if( !left || !right )
			return left == right;

		for( ; *left && *right; ++left, ++right ) {
			if( lowercase( *left ) != lowercase( *right ) )
				return false;
		}

		return *left == *right;
	}

	// <0, 0 or >0 as strcmp, ASCII letters folded; for sorting names.
	inline int compare_without_case( const char* left, const char* right ) noexcept {
		for( ; *left && lowercase( *left ) == lowercase( *right ); ++left, ++right ) {
		}

		return static_cast< unsigned char >( lowercase( *left ) ) - static_cast< unsigned char >( lowercase( *right ) );
	}

	inline bool equal_without_case( const std::string& left, const char* right ) noexcept {
		return right && left.size( ) == std::strlen( right ) && equal_without_case( left.c_str( ), right );
	}

	// whether query appears in text, ignoring case; an empty query is in any text.
	inline bool contains_without_case( const char* text, const char* query ) noexcept {
		if( !text || !query )
			return false;

		const std::size_t query_length = std::strlen( query );

		for( const char* start = text;; ++start ) {
			// how much of the query is here?
			std::size_t matched = 0;

			while( matched < query_length && start[ matched ] &&
			       lowercase( start[ matched ] ) == lowercase( query[ matched ] ) )
				++matched;

			if( matched == query_length )
				return true;

			if( !*start )
				return false;
		}
	}

	// whether text starts with the first length characters of prefix, ignoring case.
	inline bool starts_without_case( const char* text, const char* prefix, std::size_t length ) noexcept {
		if( !text || !prefix )
			return false;

		for( std::size_t at = 0; at < length; ++at ) {
			if( !text[ at ] || lowercase( text[ at ] ) != lowercase( prefix[ at ] ) )
				return false;
		}

		return true;
	}

	// whether text starts with prefix, ignoring case; any text starts with an empty prefix.
	inline bool starts_without_case( const char* text, const char* prefix ) noexcept {
		return prefix && starts_without_case( text, prefix, std::strlen( prefix ) );
	}

	inline bool starts_with( std::string_view text, std::string_view prefix ) noexcept {
		return text.substr( 0, prefix.size( ) ) == prefix;
	}

	inline bool ends_with( std::string_view text, std::string_view suffix ) noexcept {
		return text.size( ) >= suffix.size( ) && text.substr( text.size( ) - suffix.size( ) ) == suffix;
	}

	// whether one of texts is this one.
	inline bool listed( const std::vector< std::string >& texts, std::string_view text ) noexcept {
		return std::find( texts.begin( ), texts.end( ), text ) != texts.end( );
	}

	// the part of text without the blanks at either end.
	inline std::string_view trimmed( std::string_view text, std::string_view blanks = " \t\r\n" ) noexcept {
		const std::size_t first = text.find_first_not_of( blanks );
		if( first == std::string_view::npos )
			return { };

		return text.substr( first, text.find_last_not_of( blanks ) - first + 1 );
	}

	// the same as a text of its own.
	inline std::string trim( const std::string& text, const char* blanks = " \t\r\n" ) {
		return std::string{ trimmed( text, blanks ) };
	}

	// the line at position, without its end, and position moved to the next one: past the text's end after the last
	// line, and empty from there on.
	inline std::string next_line( const std::string& text, std::size_t& position ) {
		const std::size_t start = std::min( position, text.size( ) );
		const std::size_t end   = std::min( text.find( '\n', start ), text.size( ) );
		position                = end + 1;

		return text.substr( start, end - start );
	}

	// an id or name the client accepts from data and mods: a lowercase letter, then lowercase letters, digits
	// and '_', minimum to maximum bytes long.
	inline bool valid_identifier( const char* text, std::size_t minimum, std::size_t maximum ) noexcept {
		if( !text || text[ 0 ] < 'a' || text[ 0 ] > 'z' )
			return false;

		std::size_t length = 0;

		for( ; text[ length ]; ++length ) {
			const char value = text[ length ];
			const bool lower = value >= 'a' && value <= 'z';
			if( !lower && !decimal_digit( value ) && value != '_' )
				return false;
		}

		return length >= minimum && length <= maximum;
	}

	// the same for a string, which mustn't hide a '\0' either.
	inline bool valid_identifier( const std::string& text, std::size_t minimum, std::size_t maximum ) noexcept {
		return valid_identifier( text.c_str( ), minimum, maximum ) && std::strlen( text.c_str( ) ) == text.size( );
	}

	// -- numbers --

	// the C library formats and reads numbers in the process locale, and the game may not keep the "C" one; our
	// files and text always use '.'.
	inline char locale_decimal_point( ) noexcept {
		const std::lconv* locale = std::localeconv( );

		return locale && locale->decimal_point && locale->decimal_point[ 0 ] ? locale->decimal_point[ 0 ] : '.';
	}

	// value with a fixed number of decimals ("%.*f"), with a '.' whatever the locale.
	inline void format_fixed( char* out, std::size_t size, double value, int decimals ) noexcept {
		if( !out || size == 0 )
			return;

		std::snprintf( out, size, "%.*f", decimals, value );
		const char point = locale_decimal_point( );

		for( char* character = out; *character; ++character ) {
			if( *character == point )
				*character = '.';
		}
	}

	// the shortest plain decimal (no exponent) that reads back as the same float, so 0.1f is written as 0.1 and
	// not 0.100000001; '.' whatever the locale. a value no plain decimal holds keeps its exponent.
	inline std::string format_decimal( float value ) {
		// add digits until it reads back the same.
		char text[ 64 ]{ };

		for( int digits = 1; digits <= 9; ++digits ) {
			std::snprintf( text, sizeof( text ), "%.*g", digits, static_cast< double >( value ) );

			if( std::strtof( text, nullptr ) == value )
				break;
		}

		// %g may pick an exponent ("1e+10"): try it written out.
		if( std::strchr( text, 'e' ) ) {
			char plain[ 64 ]{ };

			for( int decimals = 0; decimals <= 9; ++decimals ) {
				std::snprintf( plain, sizeof( plain ), "%.*f", decimals, static_cast< double >( value ) );

				if( std::strtof( plain, nullptr ) == value ) {
					std::memcpy( text, plain, sizeof( text ) );
					break;
				}
			}
		}

		// the point the locale uses becomes ours.
		const char point = locale_decimal_point( );

		for( char& character : text ) {
			if( character == point )
				character = '.';
		}

		return text;
	}

	// a decimal number written with '.' (an exponent is allowed), whatever the locale. false for any other text,
	// and for a number out of range.
	inline bool parse_decimal( std::string text, double& value ) {
		if( text.empty( ) || text.find_first_not_of( "0123456789+-.eE" ) != std::string::npos )
			return false;

		// strtod wants the point the locale uses.
		const char point = locale_decimal_point( );

		for( char& character : text ) {
			if( character == '.' )
				character = point;
		}

		// all of the text has to be the number.
		errno = 0;
		char* end{ };

		const double parsed = std::strtod( text.c_str( ), &end );
		if( end != text.c_str( ) + text.size( ) || errno == ERANGE || !std::isfinite( parsed ) )
			return false;

		value = parsed;
		return true;
	}

	// whether snprintf's text fitted a buffer of size bytes; written is what it returned.
	inline bool fits( int written, std::size_t size ) noexcept {
		return written > 0 && static_cast< std::size_t >( written ) < size;
	}

	// a whole number of digits and nothing else, up to maximum. false, leaving value as it was, for any other text.
	inline bool parse_digits( std::string_view text, std::uint64_t maximum, std::uint64_t& value ) noexcept {
		if( !all_digits( text ) )
			return false;

		// digit by digit, stopping before it overflows.
		std::uint64_t parsed{ };

		for( const char digit : text ) {
			const auto next = static_cast< std::uint64_t >( digit - '0' );
			if( next > maximum || parsed > ( maximum - next ) / 10 )
				return false;

			parsed = parsed * 10 + next;
		}

		value = parsed;
		return true;
	}

	// the number that count digits of text make from at on, eight of them at most; -1 when the text ends before that or
	// has anything else there.
	inline std::int32_t number_at( std::string_view text, std::size_t at, std::size_t count ) noexcept {
		if( count > 8 || at > text.size( ) || count > text.size( ) - at )
			return -1;

		std::uint64_t number{ };
		return parse_digits( text.substr( at, count ), 99999999, number ) ? static_cast< std::int32_t >( number ) : -1;
	}

	// a text's next word, up to white space; text goes on behind it. empty at the text's end.
	inline std::string_view next_word( std::string_view& text ) noexcept {
		constexpr const char* white_space{ " \t\n\v\f\r" };

		text.remove_prefix( std::min( text.find_first_not_of( white_space ), text.size( ) ) );

		const std::string_view word = text.substr( 0, text.find_first_of( white_space ) );
		text.remove_prefix( word.size( ) );

		return word;
	}

	// a number as a player types it in a field: a decimal comma is a point.
	inline std::string typed_number( std::string text ) {
		std::replace( text.begin( ), text.end( ), ',', '.' );
		return text;
	}

	// a whole number, optionally negative, in a 32 bit range. a fraction is allowed and dropped ("3.000000",
	// which RmlUi hands over for integers). false, leaving value as it was, for anything else: empty text,
	// spaces, signs other than '-', trailing text or an overflow.
	inline bool parse_whole( const char* text, std::int32_t& value ) noexcept {
		if( !text )
			return false;

		// a '-' may come first, then it needs a digit.
		const bool negative = *text == '-';
		if( negative )
			++text;

		if( !decimal_digit( *text ) )
			return false;

		// INT_MIN has the largest digits; a positive number is checked once more below.
		std::int64_t parsed{ };

		for( ; decimal_digit( *text ); ++text ) {
			parsed = parsed * 10 + ( *text - '0' );
			if( parsed > 2147483648 )
				return false;
		}

		// drop the fraction.
		if( *text == '.' ) {
			for( ++text; decimal_digit( *text ); ++text ) {
			}
		}

		if( *text != '\0' )
			return false;

		if( negative )
			parsed = -parsed;

		if( parsed > 2147483647 )
			return false;

		value = static_cast< std::int32_t >( parsed );
		return true;
	}

	// bytes as lowercase hex, two digits each.
	inline std::string hex_text( const void* data, std::size_t size ) {
		static constexpr char digits[]{ "0123456789abcdef" };
		const auto*           bytes = static_cast< const unsigned char* >( data );
		std::string           text( size * 2, '0' );

		for( std::size_t index = 0; index < size; ++index ) {
			text[ index * 2 ]     = digits[ bytes[ index ] >> 4 ];
			text[ index * 2 + 1 ] = digits[ bytes[ index ] & 15 ];
		}

		return text;
	}

	// exactly size * 2 hex digits (either case) into size bytes; false, with some of out written, for any other
	// length or character.
	inline bool parse_hex( const char* text, std::size_t length, void* out, std::size_t size ) noexcept {
		if( !text || length != size * 2 )
			return false;

		auto* bytes = static_cast< unsigned char* >( out );

		for( std::size_t index = 0; index < size; ++index ) {
			const int high = hex_value( text[ index * 2 ] );
			const int low  = hex_value( text[ index * 2 + 1 ] );
			if( high < 0 || low < 0 )
				return false;

			bytes[ index ] = static_cast< unsigned char >( high << 4 | low );
		}

		return true;
	}

	// -- a pick for each map --

	// a text setting that keeps a pick for each map has one "map key" a line. picks_set replaces a map's key, or takes
	// its line out for an empty one; picks_get returns a map's key, empty for none.
	inline std::string picks_set( const std::string& text, const std::string& map, const std::string& key ) {
		// every other map's line stays.
		std::string result;
		std::size_t at = 0;
		while( at < text.size( ) ) {
			std::size_t end = text.find( '\n', at );
			if( end == std::string::npos )
				end = text.size( );

			const std::string line = text.substr( at, end - at );
			if( !line.empty( ) && line.compare( 0, map.size( ) + 1, map + " " ) != 0 )
				result += line + "\n";

			at = end + 1;
		}

		// this map's goes last; an empty key takes its pick back.
		if( !map.empty( ) && !key.empty( ) )
			result += map + " " + key + "\n";

		return result;
	}

	inline std::string picks_get( const std::string& text, const std::string& map ) {
		if( map.empty( ) )
			return { };

		std::size_t at = 0;
		while( at < text.size( ) ) {
			std::size_t end = text.find( '\n', at );
			if( end == std::string::npos )
				end = text.size( );

			// is this the map's line? its key follows the space.
			if( text.compare( at, map.size( ) + 1, map + " " ) == 0 )
				return text.substr( at + map.size( ) + 1, end - at - map.size( ) - 1 );

			at = end + 1;
		}

		return { };
	}
}
