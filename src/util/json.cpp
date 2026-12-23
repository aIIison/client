#include "json.h"

#include "text.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <utility>

// JSON: the parser, reading members of what it parsed, and the writer.

namespace p2sr::json {
	namespace {
		// puts one more digit at the end of a number; false, leaving it as it was, when it would overflow.
		bool append_digit( std::int64_t& number, char character ) noexcept {
			const int digit = character - '0';
			if( number > ( ( std::numeric_limits< std::int64_t >::max )( ) - digit ) / 10 )
				return false;

			number = number * 10 + digit;
			return true;
		}

		// a recursive descent parser over one buffer.
		class Parser {
		public:
			Parser( const char* text, std::size_t size ) noexcept
			    : m_text{ text }, m_end{ text + size }, m_position{ text } {
			}

			// one value, with only blanks around it.
			bool document( value_t& out ) {
				skip_space( );

				if( !value( out, 0 ) )
					return false;

				skip_space( );

				if( m_position != m_end )
					return fail( "trailing characters" );

				return true;
			}

			std::string error( ) const {
				return m_error + " at offset " + std::to_string( m_position - m_text );
			}

		private:
			// the first reason is the one that counts.
			bool fail( const char* reason ) {
				if( m_error.empty( ) )
					m_error = reason;

				return false;
			}

			// -- reading characters --

			// whether the next character is this one.
			bool at( char character ) const noexcept {
				return m_position < m_end && *m_position == character;
			}

			bool at_digit( ) const noexcept {
				return m_position < m_end && decimal_digit( *m_position );
			}

			// steps over the next character when it is this one.
			bool take( char character ) noexcept {
				if( !at( character ) )
					return false;

				++m_position;
				return true;
			}

			void skip_space( ) noexcept {
				while( at( ' ' ) || at( '\t' ) || at( '\n' ) || at( '\r' ) )
					++m_position;
			}

			// true, false or null.
			bool literal( const char* word ) {
				const std::size_t length = std::strlen( word );
				const auto        left   = static_cast< std::size_t >( m_end - m_position );
				if( left < length || std::memcmp( m_position, word, length ) != 0 )
					return fail( "bad literal" );

				m_position += length;
				return true;
			}

			// -- values --

			bool value( value_t& out, std::size_t depth ) {
				if( depth > max_depth )
					return fail( "nested too deep" );

				if( m_position >= m_end )
					return fail( "unexpected end" );

				// the first character says what it is.
				switch( *m_position ) {
				case '{':
					return object( out, depth );
				case '[':
					return array( out, depth );
				case '"':
					out.m_type = type_t::string;
					return string( out.m_text );
				case 't':
					out.m_type    = type_t::boolean;
					out.m_boolean = true;
					return literal( "true" );
				case 'f':
					out.m_type    = type_t::boolean;
					out.m_boolean = false;
					return literal( "false" );
				case 'n':
					out.m_type = type_t::null;
					return literal( "null" );
				default:
					return number( out );
				}
			}

			bool object( value_t& out, std::size_t depth ) {
				out.m_type = type_t::object;
				++m_position;
				skip_space( );

				// nothing in it?
				if( take( '}' ) )
					return true;

				for( ;; ) {
					skip_space( );

					// the member's name.
					if( !at( '"' ) )
						return fail( "expected a key" );

					std::string key;

					if( !string( key ) )
						return false;

					skip_space( );

					if( !take( ':' ) )
						return fail( "expected ':'" );

					// its value.
					skip_space( );
					out.m_keys.push_back( std::move( key ) );
					out.m_items.emplace_back( );

					if( !value( out.m_items.back( ), depth + 1 ) )
						return false;

					// the end, or another member.
					skip_space( );

					if( m_position >= m_end )
						return fail( "unexpected end" );

					if( take( '}' ) )
						return true;

					if( !take( ',' ) )
						return fail( "expected ',' or '}'" );
				}
			}

			bool array( value_t& out, std::size_t depth ) {
				out.m_type = type_t::array;
				++m_position;
				skip_space( );

				// nothing in it?
				if( take( ']' ) )
					return true;

				for( ;; ) {
					skip_space( );
					out.m_items.emplace_back( );

					if( !value( out.m_items.back( ), depth + 1 ) )
						return false;

					// the end, or another element.
					skip_space( );

					if( m_position >= m_end )
						return fail( "unexpected end" );

					if( take( ']' ) )
						return true;

					if( !take( ',' ) )
						return fail( "expected ',' or ']'" );
				}
			}

			// -- strings --

			bool string( std::string& out ) {
				++m_position;

				for( ;; ) {
					if( m_position >= m_end )
						return fail( "unterminated string" );

					// the closing quote?
					const char character = *m_position++;
					if( character == '"' )
						return true;

					if( static_cast< unsigned char >( character ) < 0x20 )
						return fail( "control character in string" );

					// a character as it is, or an escape.
					if( character != '\\' )
						out += character;
					else if( !escape( out ) )
						return false;
				}
			}

			// what follows a backslash.
			bool escape( std::string& out ) {
				if( m_position >= m_end )
					return fail( "unterminated escape" );

				const char character = *m_position++;
				switch( character ) {
				case '"':
				case '\\':
				case '/':
					out += character;
					return true;
				case 'b':
					out += '\b';
					return true;
				case 'f':
					out += '\f';
					return true;
				case 'n':
					out += '\n';
					return true;
				case 'r':
					out += '\r';
					return true;
				case 't':
					out += '\t';
					return true;
				case 'u':
					return unicode_escape( out );
				default:
					return fail( "bad escape" );
				}
			}

			// what follows \u: four hex digits, or a surrogate pair of them for a character past U+FFFF.
			bool unicode_escape( std::string& out ) {
				std::uint32_t code_point{ };
				if( !hex4( code_point ) )
					return fail( "bad \\u escape" );

				// a low half can't come first.
				if( code_point >= 0xDC00 && code_point <= 0xDFFF )
					return fail( "unpaired surrogate" );

				// a high half must be followed by its low one.
				if( code_point >= 0xD800 && code_point <= 0xDBFF ) {
					const bool another = m_end - m_position >= 2 && m_position[ 0 ] == '\\' && m_position[ 1 ] == 'u';
					if( !another )
						return fail( "unpaired surrogate" );

					m_position += 2;

					std::uint32_t low{ };
					if( !hex4( low ) || low < 0xDC00 || low > 0xDFFF )
						return fail( "unpaired surrogate" );

					code_point = 0x10000 + ( ( code_point - 0xD800 ) << 10 ) + ( low - 0xDC00 );
				}

				append_utf8( out, code_point );
				return true;
			}

			bool hex4( std::uint32_t& out ) noexcept {
				if( m_end - m_position < 4 )
					return false;

				// each digit adds four bits.
				out = 0;

				for( int index = 0; index < 4; ++index ) {
					const int digit = hex_value( m_position[ index ] );
					if( digit < 0 )
						return false;

					out = ( out << 4 ) | static_cast< std::uint32_t >( digit );
				}

				m_position += 4;
				return true;
			}

			static void append_utf8( std::string& out, std::uint32_t code_point ) {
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

			// -- numbers --

			// parsed by hand: strtod depends on the process locale, which the game may change.
			bool number( value_t& out ) {
				const bool negative = take( '-' );

				// a whole number has no zero in front.
				if( !at_digit( ) )
					return fail( "unexpected character" );

				if( *m_position == '0' && m_position + 1 < m_end && decimal_digit( m_position[ 1 ] ) )
					return fail( "leading zero" );

				// read it both as a double and, while it fits, as an integer.
				double       value{ };
				std::int64_t integer{ };
				bool         integral{ true };

				while( at_digit( ) ) {
					value    = value * 10.0 + ( *m_position - '0' );
					integral = append_digit( integer, *m_position ) && integral;
					++m_position;
				}

				// a fraction or an exponent makes it a decimal.
				if( take( '.' ) ) {
					integral = false;

					if( !fraction( value ) )
						return false;
				}

				if( take( 'e' ) || take( 'E' ) ) {
					integral = false;

					if( !exponent( value ) )
						return false;
				}

				out.m_type     = type_t::number;
				out.m_number   = negative ? -value : value;
				out.m_integral = integral;

				if( integral )
					out.m_integer = negative ? -integer : integer;
				else
					out.m_integer = static_cast< std::int64_t >( out.m_number );

				return true;
			}

			// the digits after the '.', added to value.
			bool fraction( double& value ) {
				if( !at_digit( ) )
					return fail( "bad fraction" );

				double scale{ 0.1 };

				while( at_digit( ) ) {
					value += ( *m_position - '0' ) * scale;
					scale *= 0.1;
					++m_position;
				}

				return true;
			}

			// the power of ten after the 'e', put on value.
			bool exponent( double& value ) {
				const bool negative = take( '-' );

				if( !negative )
					take( '+' );

				if( !at_digit( ) )
					return fail( "bad exponent" );

				// far past what a double holds, more digits change nothing.
				int power{ };

				while( at_digit( ) ) {
					if( power < 10000 )
						power = power * 10 + ( *m_position - '0' );

					++m_position;
				}

				value *= std::pow( 10.0, negative ? -power : power );
				return true;
			}

			// the text, its end, and the next character.
			const char* m_text;
			const char* m_end;
			const char* m_position;

			std::string m_error;
		};

		// digits only, with an optional leading '-'; false for anything else.
		bool parse_integer_text( const std::string& text, std::int64_t& out ) noexcept {
			if( text.empty( ) )
				return false;

			// a '-' may come first, then it needs digits.
			const bool        negative = text[ 0 ] == '-';
			const std::size_t first    = negative ? 1 : 0;
			if( first == text.size( ) )
				return false;

			std::int64_t value{ };

			for( std::size_t index = first; index < text.size( ); ++index )
				if( !decimal_digit( text[ index ] ) || !append_digit( value, text[ index ] ) )
					return false;

			out = negative ? -value : value;

			return true;
		}
	}

	bool parse( const char* text, std::size_t size, value_t& out, std::string* error ) {
		out = { };

		if( !text ) {
			if( error )
				*error = "no input";

			return false;
		}

		Parser     parser{ text, size };
		const bool parsed = parser.document( out );
		if( !parsed && error )
			*error = parser.error( );

		return parsed;
	}

	// -- reading members --

	const value_t* member( const value_t& value, const char* key ) noexcept {
		if( value.m_type != type_t::object || !key )
			return nullptr;

		for( std::size_t index = 0; index < value.m_keys.size( ); ++index ) {
			if( value.m_keys[ index ] == key )
				return &value.m_items[ index ];
		}

		return nullptr;
	}

	std::int64_t integer( const value_t& object, const char* key, std::int64_t fallback ) noexcept {
		const value_t* found = member( object, key );
		if( !found )
			return fallback;

		if( found->m_type == type_t::number )
			return found->m_integer;

		// digits in a string count too.
		std::int64_t value{ };
		if( found->m_type == type_t::string && parse_integer_text( found->m_text, value ) )
			return value;

		return fallback;
	}

	double number( const value_t& object, const char* key, double fallback ) noexcept {
		const value_t* found = member( object, key );

		return found && found->m_type == type_t::number ? found->m_number : fallback;
	}

	bool boolean( const value_t& object, const char* key, bool fallback ) noexcept {
		const value_t* found = member( object, key );
		if( !found )
			return fallback;

		if( found->m_type == type_t::boolean )
			return found->m_boolean;

		if( found->m_type == type_t::number )
			return found->m_integer != 0;

		return fallback;
	}

	std::string text( const value_t& object, const char* key ) {
		const value_t* found = member( object, key );
		if( !found )
			return { };

		if( found->m_type == type_t::string )
			return found->m_text;

		if( found->m_type == type_t::number && found->m_integral )
			return std::to_string( found->m_integer );

		return { };
	}

	std::string quoted( const std::string& text ) {
		std::string out = "\"";

		for( const char character : text ) {
			const auto byte = static_cast< unsigned char >( character );

			// a backslash goes before a quote or another one; control characters are written as \u escapes.
			if( character == '"' || character == '\\' ) {
				out += '\\';
				out += character;
			}
			else if( byte < 0x20 ) {
				char escape[ 8 ];
				std::snprintf( escape, sizeof( escape ), "\\u%04x", byte );
				out += escape;
			}
			else {
				out += character;
			}
		}

		return out + "\"";
	}

	// -- the writer --

	// what comes before a value: nothing after its key, else a comma and a line of its own.
	void writer_t::value_prefix( ) {
		if( m_after_key ) {
			m_after_key = false;
			return;
		}

		// the root value starts the text.
		if( m_levels.empty( ) )
			return;

		// a comma after the one before, then a line of its own.
		if( m_levels.back( ).m_filled )
			m_text += ',';

		m_levels.back( ).m_filled = true;
		m_text += '\n';
		m_text.append( m_levels.size( ) * 2, ' ' );
	}

	void writer_t::open( char bracket ) {
		value_prefix( );
		m_text += bracket;
		m_levels.push_back( { false } );
	}

	void writer_t::close( char bracket ) {
		// an empty container stays on one line.
		const bool filled = !m_levels.empty( ) && m_levels.back( ).m_filled;

		if( !m_levels.empty( ) )
			m_levels.pop_back( );

		if( filled ) {
			m_text += '\n';
			m_text.append( m_levels.size( ) * 2, ' ' );
		}

		m_text += bracket;
	}

	void writer_t::begin_object( ) {
		open( '{' );
	}

	void writer_t::end_object( ) {
		close( '}' );
	}

	void writer_t::begin_array( ) {
		open( '[' );
	}

	void writer_t::end_array( ) {
		close( ']' );
	}

	void writer_t::key( const std::string& name ) {
		value_prefix( );
		m_text += quoted( name ) + ": ";
		m_after_key = true;
	}

	void writer_t::string( const std::string& text ) {
		value_prefix( );
		m_text += quoted( text );
	}

	void writer_t::integer( std::int64_t value ) {
		value_prefix( );
		m_text += std::to_string( value );
	}

	void writer_t::number( double value ) {
		value_prefix( );

		// JSON has no infinity and no NaN.
		if( !std::isfinite( value ) ) {
			m_text += "null";
			return;
		}

		// 15 digits when they read back the same, else 17.
		char text[ 32 ];
		std::snprintf( text, sizeof( text ), "%.15g", value );

		if( std::strtod( text, nullptr ) != value )
			std::snprintf( text, sizeof( text ), "%.17g", value );

		m_text += text;
	}

	void writer_t::boolean( bool flag ) {
		value_prefix( );
		m_text += flag ? "true" : "false";
	}

	void writer_t::null( ) {
		value_prefix( );
		m_text += "null";
	}

	void writer_t::member( const std::string& name, const std::string& text ) {
		key( name );
		string( text );
	}

	void writer_t::member( const std::string& name, const char* text ) {
		key( name );
		string( text );
	}

	void writer_t::member( const std::string& name, std::int64_t value ) {
		key( name );
		integer( value );
	}

	void writer_t::member( const std::string& name, bool flag ) {
		key( name );
		boolean( flag );
	}
}
