#include "json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>

namespace p2sr::json {
	namespace {
		// a recursive descent parser over one buffer.
		class Parser {
		public:
			Parser( const char* text, std::size_t size ) noexcept
			    : m_text{ text }, m_end{ text + size }, m_position{ text } {
			}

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
			bool fail( const char* reason ) {
				if( m_error.empty( ) )
					m_error = reason;

				return false;
			}

			void skip_space( ) noexcept {
				while( m_position < m_end &&
				       ( *m_position == ' ' || *m_position == '\t' || *m_position == '\n' || *m_position == '\r' ) )
					++m_position;
			}

			bool literal( const char* word ) noexcept {
				const std::size_t length = std::strlen( word );
				if( static_cast< std::size_t >( m_end - m_position ) < length ||
				    std::memcmp( m_position, word, length ) != 0 )
					return false;

				m_position += length;

				return true;
			}

			bool value( value_t& out, std::size_t depth ) {
				if( depth > max_depth )
					return fail( "nested too deep" );

				if( m_position >= m_end )
					return fail( "unexpected end" );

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

					return literal( "true" ) || fail( "bad literal" );
				case 'f':
					out.m_type    = type_t::boolean;
					out.m_boolean = false;

					return literal( "false" ) || fail( "bad literal" );
				case 'n':
					out.m_type = type_t::null;

					return literal( "null" ) || fail( "bad literal" );
				default:
					return number( out );
				}
			}

			bool object( value_t& out, std::size_t depth ) {
				out.m_type = type_t::object;
				++m_position;
				skip_space( );

				if( m_position < m_end && *m_position == '}' ) {
					++m_position;
					return true;
				}

				for( ;; ) {
					skip_space( );

					if( m_position >= m_end || *m_position != '"' )
						return fail( "expected a key" );

					std::string key;

					if( !string( key ) )
						return false;

					skip_space( );

					if( m_position >= m_end || *m_position != ':' )
						return fail( "expected ':'" );

					++m_position;
					skip_space( );
					out.m_keys.push_back( std::move( key ) );
					out.m_items.emplace_back( );

					if( !value( out.m_items.back( ), depth + 1 ) )
						return false;

					skip_space( );

					if( m_position >= m_end )
						return fail( "unexpected end" );

					if( *m_position == '}' ) {
						++m_position;
						return true;
					}

					if( *m_position != ',' )
						return fail( "expected ',' or '}'" );

					++m_position;
				}
			}

			bool array( value_t& out, std::size_t depth ) {
				out.m_type = type_t::array;
				++m_position;
				skip_space( );

				if( m_position < m_end && *m_position == ']' ) {
					++m_position;
					return true;
				}

				for( ;; ) {
					skip_space( );
					out.m_items.emplace_back( );

					if( !value( out.m_items.back( ), depth + 1 ) )
						return false;

					skip_space( );

					if( m_position >= m_end )
						return fail( "unexpected end" );

					if( *m_position == ']' ) {
						++m_position;
						return true;
					}

					if( *m_position != ',' )
						return fail( "expected ',' or ']'" );

					++m_position;
				}
			}

			static int hex_digit( char character ) noexcept {
				if( character >= '0' && character <= '9' )
					return character - '0';

				if( character >= 'a' && character <= 'f' )
					return character - 'a' + 10;

				if( character >= 'A' && character <= 'F' )
					return character - 'A' + 10;

				return -1;
			}

			bool hex4( std::uint32_t& out ) noexcept {
				if( m_end - m_position < 4 )
					return false;

				out = 0;

				for( int index = 0; index < 4; ++index ) {
					const int digit = hex_digit( m_position[ index ] );
					if( digit < 0 )
						return false;

					out = ( out << 4 ) | static_cast< std::uint32_t >( digit );
				}

				m_position += 4;

				return true;
			}

			static void append_utf8( std::string& out, std::uint32_t code_point ) {
				if( code_point < 0x80 ) {
					out += static_cast< char >( code_point );
				}
				else if( code_point < 0x800 ) {
					out += static_cast< char >( 0xC0 | ( code_point >> 6 ) );
					out += static_cast< char >( 0x80 | ( code_point & 0x3F ) );
				}
				else if( code_point < 0x10000 ) {
					out += static_cast< char >( 0xE0 | ( code_point >> 12 ) );
					out += static_cast< char >( 0x80 | ( ( code_point >> 6 ) & 0x3F ) );
					out += static_cast< char >( 0x80 | ( code_point & 0x3F ) );
				}
				else {
					out += static_cast< char >( 0xF0 | ( code_point >> 18 ) );
					out += static_cast< char >( 0x80 | ( ( code_point >> 12 ) & 0x3F ) );
					out += static_cast< char >( 0x80 | ( ( code_point >> 6 ) & 0x3F ) );
					out += static_cast< char >( 0x80 | ( code_point & 0x3F ) );
				}
			}

			bool string( std::string& out ) {
				++m_position;

				for( ;; ) {
					if( m_position >= m_end )
						return fail( "unterminated string" );

					const char character = *m_position++;
					if( character == '"' )
						return true;

					if( static_cast< unsigned char >( character ) < 0x20 )
						return fail( "control character in string" );

					if( character != '\\' ) {
						out += character;
						continue;
					}

					if( m_position >= m_end )
						return fail( "unterminated escape" );

					const char escape = *m_position++;
					switch( escape ) {
					case '"':
					case '\\':
					case '/':
						out += escape;
						break;
					case 'b':
						out += '\b';
						break;
					case 'f':
						out += '\f';
						break;
					case 'n':
						out += '\n';
						break;
					case 'r':
						out += '\r';
						break;
					case 't':
						out += '\t';
						break;
					case 'u': {
						std::uint32_t code_point{ };
						if( !hex4( code_point ) )
							return fail( "bad \\u escape" );

						// a high surrogate must be followed by its low half.
						if( code_point >= 0xD800 && code_point <= 0xDBFF ) {
							std::uint32_t low{ };

							if( m_end - m_position < 2 || m_position[ 0 ] != '\\' || m_position[ 1 ] != 'u' )
								return fail( "unpaired surrogate" );

							m_position += 2;

							if( !hex4( low ) || low < 0xDC00 || low > 0xDFFF )
								return fail( "unpaired surrogate" );

							code_point = 0x10000 + ( ( code_point - 0xD800 ) << 10 ) + ( low - 0xDC00 );
						}
						else if( code_point >= 0xDC00 && code_point <= 0xDFFF ) {
							return fail( "unpaired surrogate" );
						}

						append_utf8( out, code_point );
						break;
					}
					default:
						return fail( "bad escape" );
					}
				}
			}

			// numbers are parsed by hand: strtod depends on the process locale,
			// which the game may change.
			bool number( value_t& out ) {
				const char* begin    = m_position;
				const bool  negative = m_position < m_end && *m_position == '-';
				if( negative )
					++m_position;

				if( m_position >= m_end || *m_position < '0' || *m_position > '9' )
					return fail( "unexpected character" );

				if( *m_position == '0' && m_position + 1 < m_end && m_position[ 1 ] >= '0' && m_position[ 1 ] <= '9' )
					return fail( "leading zero" );

				double       value{ };
				std::int64_t integer{ };
				bool         integer_fits{ true };
				while( m_position < m_end && *m_position >= '0' && *m_position <= '9' ) {
					const int digit = *m_position - '0';
					value           = value * 10.0 + digit;

					if( integer > ( ( std::numeric_limits< std::int64_t >::max )( ) - digit ) / 10 )
						integer_fits = false;
					else
						integer = integer * 10 + digit;

					++m_position;
				}

				bool integral{ true };

				if( m_position < m_end && *m_position == '.' ) {
					integral = false;
					++m_position;

					if( m_position >= m_end || *m_position < '0' || *m_position > '9' )
						return fail( "bad fraction" );

					double scale{ 0.1 };
					while( m_position < m_end && *m_position >= '0' && *m_position <= '9' ) {
						value += ( *m_position - '0' ) * scale;
						scale *= 0.1;
						++m_position;
					}
				}

				if( m_position < m_end && ( *m_position == 'e' || *m_position == 'E' ) ) {
					integral = false;
					++m_position;
					bool exponent_negative{ };

					if( m_position < m_end && ( *m_position == '+' || *m_position == '-' ) )
						exponent_negative = *m_position++ == '-';

					if( m_position >= m_end || *m_position < '0' || *m_position > '9' )
						return fail( "bad exponent" );

					int exponent{ };
					while( m_position < m_end && *m_position >= '0' && *m_position <= '9' ) {
						if( exponent < 10000 )
							exponent = exponent * 10 + ( *m_position - '0' );

						++m_position;
					}

					value *= std::pow( 10.0, exponent_negative ? -exponent : exponent );
				}

				if( m_position == begin )
					return fail( "unexpected character" );

				out.m_type     = type_t::number;
				out.m_number   = negative ? -value : value;
				out.m_integral = integral && integer_fits;
				out.m_integer  = out.m_integral ? ( negative ? -integer : integer )
				                                : static_cast< std::int64_t >( out.m_number );

				return true;
			}

			const char* m_text;
			const char* m_end;
			const char* m_position;
			std::string m_error;
		};

		// digits only, with an optional leading '-'; false for anything else.
		bool parse_integer_text( const std::string& text, std::int64_t& out ) noexcept {
			if( text.empty( ) )
				return false;

			std::size_t index{ };
			const bool  negative = text[ 0 ] == '-';
			if( negative )
				index = 1;

			if( index >= text.size( ) )
				return false;

			std::int64_t value{ };

			for( ; index < text.size( ); ++index ) {
				if( text[ index ] < '0' || text[ index ] > '9' )
					return false;

				const int digit = text[ index ] - '0';
				if( value > ( ( std::numeric_limits< std::int64_t >::max )( ) - digit ) / 10 )
					return false;

				value = value * 10 + digit;
			}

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

	void writer_t::value_prefix( ) {
		if( m_after_key ) {
			m_after_key = false;
			return;
		}

		if( m_levels.empty( ) )
			return;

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

		if( !std::isfinite( value ) ) {
			m_text += "null";
			return;
		}

		// the shortest of 15 and 17 digits that reads back the same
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
