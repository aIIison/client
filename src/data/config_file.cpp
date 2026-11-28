#include "config_file.h"

#include <cerrno>
#include <climits>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace p2sr {

	namespace {
		bool blank( char character ) noexcept {
			return character == ' ' || character == '\t';
		}

		std::string trim( const std::string& text ) {
			std::size_t begin = 0;
			std::size_t end   = text.size( );
			while( begin < end && blank( text[ begin ] ) )
				++begin;
			while( end > begin && blank( text[ end - 1 ] ) )
				--end;
			return text.substr( begin, end - begin );
		}

		// the C library reads and writes numbers in the process locale, and
		// the game may not keep the "C" one; the file always uses '.'.
		char locale_point( ) noexcept {
			const std::lconv* locale = std::localeconv( );
			return locale && locale->decimal_point && locale->decimal_point[ 0 ] ? locale->decimal_point[ 0 ] : '.';
		}

		bool parse_double( std::string text, double& value ) {
			if( text.empty( ) || text.find_first_not_of( "0123456789+-.eE" ) != std::string::npos )
				return false;

			const char point = locale_point( );
			for( char& character : text )
				if( character == '.' )
					character = point;

			errno = 0;
			char*        end{ };
			const double parsed = std::strtod( text.c_str( ), &end );
			if( end != text.c_str( ) + text.size( ) || errno == ERANGE || !std::isfinite( parsed ) )
				return false;

			value = parsed;
			return true;
		}

		bool parse_integer( const std::string& text, double& value ) {
			std::size_t index = text.size( ) && ( text[ 0 ] == '-' || text[ 0 ] == '+' ) ? 1 : 0;
			if( index == text.size( ) || text.size( ) - index > 10 )
				return false;
			for( ; index < text.size( ); ++index )
				if( text[ index ] < '0' || text[ index ] > '9' )
					return false;

			const long long parsed = std::strtoll( text.c_str( ), nullptr, 10 );
			if( parsed < INT_MIN || parsed > INT_MAX )
				return false;

			value = static_cast< double >( parsed );
			return true;
		}

		void escape( const std::string& text, std::string& out ) {
			out += '"';
			for( const char character : text ) {
				switch( character ) {
				case '\\':
					out += "\\\\";
					break;
				case '"':
					out += "\\\"";
					break;
				case '\n':
					out += "\\n";
					break;
				case '\r':
					out += "\\r";
					break;
				case '\t':
					out += "\\t";
					break;
				default:
					out += character;
					break;
				}
			}
			out += '"';
		}

		// the quoted value starting at text[ 0 ] == '"'; only blanks may follow it.
		bool unescape( const std::string& text, std::string& value ) {
			value.clear( );
			for( std::size_t index = 1; index < text.size( ); ++index ) {
				const char character = text[ index ];
				if( character == '"' )
					return index + 1 == text.size( );
				if( character != '\\' ) {
					value += character;
					continue;
				}

				if( ++index == text.size( ) )
					return false;

				switch( text[ index ] ) {
				case '\\':
					value += '\\';
					break;
				case '"':
					value += '"';
					break;
				case 'n':
					value += '\n';
					break;
				case 'r':
					value += '\r';
					break;
				case 't':
					value += '\t';
					break;
				default:
					return false;
				}
			}

			return false;
		}
	}

	bool config_name_valid( const char* name ) noexcept {
		if( !name || !name[ 0 ] )
			return false;

		for( const char* character = name; *character; ++character ) {
			const char value = *character;
			const bool valid = ( value >= 'a' && value <= 'z' ) || ( value >= 'A' && value <= 'Z' ) || ( value >= '0' && value <= '9' ) || value == '_' ||
			                   value == '.' || value == '-';
			if( !valid )
				return false;
		}

		return true;
	}

	int config_section( const std::string& name ) noexcept {
		if( name == config_shared_section )
			return 0;

		for( std::size_t profile = 0; profile < config_profile_count; ++profile )
			if( name == config_profile_name( static_cast< config_profile_t >( profile ) ) )
				return static_cast< int >( profile ) + 1;
		return -1;
	}

	config_parse_t parse_config( const std::string& text, config_document_t& document ) {
		document = { 0, { }, {} };

		std::size_t position = 0;
		if( text.compare( 0, 3, "\xEF\xBB\xBF" ) == 0 )
			position = 3;

		// keep reading after a bad line: a newer file's version decides
		// first, so it is left alone instead of being called corrupt.
		bool        malformed{ };
		bool        versioned{ };
		std::string section;
		while( position <= text.size( ) ) {
			std::size_t end = text.find( '\n', position );
			if( end == std::string::npos )
				end = text.size( );

			std::string line = text.substr( position, end - position );
			position         = end + 1;
			if( !line.empty( ) && line.back( ) == '\r' )
				line.pop_back( );
			line = trim( line );
			if( line.empty( ) || line[ 0 ] == '#' || line[ 0 ] == ';' )
				continue;

			if( line.find( '\0' ) != std::string::npos ) {
				malformed = true;
				continue;
			}

			if( line[ 0 ] == '[' ) {
				section = line.back( ) == ']' ? trim( line.substr( 1, line.size( ) - 2 ) ) : std::string{ };
				if( config_section( section ) < 0 )
					malformed = true;
				continue;
			}

			const std::size_t equals = line.find( '=' );
			if( equals == std::string::npos ) {
				malformed = true;
				continue;
			}

			config_line_t     entry{ section, trim( line.substr( 0, equals ) ), { }, false };
			const std::string raw = trim( line.substr( equals + 1 ) );
			if( !config_name_valid( entry.m_name.c_str( ) ) ) {
				malformed = true;
				continue;
			}

			if( !raw.empty( ) && raw[ 0 ] == '"' ) {
				entry.m_quoted = true;
				if( !unescape( raw, entry.m_value ) ) {
					malformed = true;
					continue;
				}
			} else if( raw.find( '"' ) != std::string::npos ) {
				malformed = true;
				continue;
			} else {
				entry.m_value = raw;
			}

			// before any section: the file's own header.
			if( section.empty( ) ) {
				double version{ };
				if( entry.m_name == "version" && !entry.m_quoted && parse_integer( entry.m_value, version ) && version >= 1 ) {
					document.m_version = static_cast< std::uint32_t >( version );
					versioned          = true;
				} else if( entry.m_name == "profile" && config_section( entry.m_value ) > 0 ) {
					document.m_profile = entry.m_value;
				} else {
					malformed = true;
				}
				continue;
			}

			document.m_lines.push_back( std::move( entry ) );
		}

		if( versioned && document.m_version > config_file_version )
			return config_parse_t::newer;
		if( malformed || !versioned )
			return config_parse_t::malformed;

		return config_parse_t::parsed;
	}

	std::string format_config( const config_document_t& document ) {
		std::string text;
		text += "# P2SR Client settings. The client rewrites this file when settings change;\n";
		text += "# edit it while the game is closed. [shared] applies to every profile, the\n";
		text += "# other sections hold per-profile values. Text is in double quotes.\n";
		text += "version = " + std::to_string( document.m_version ) + "\n";
		if( !document.m_profile.empty( ) )
			text += "profile = " + document.m_profile + "\n";

		for( int section = 0; section <= static_cast< int >( config_profile_count ); ++section ) {
			const char* name = section == 0 ? config_shared_section : config_profile_name( static_cast< config_profile_t >( section - 1 ) );
			text += "\n[";
			text += name;
			text += "]\n";
			for( const config_line_t& line : document.m_lines ) {
				if( config_section( line.m_section ) != section )
					continue;

				text += line.m_name;
				text += " = ";
				if( line.m_quoted )
					escape( line.m_value, text );
				else
					text += line.m_value;
				text += '\n';
			}
		}

		return text;
	}

	std::string format_config_number( setting_type_t type, double value ) {
		char buffer[ 64 ]{ };
		if( type == setting_type_t::decimal ) {
			// the shortest text that reads back as the same float, so 0.1f
			// is written as 0.1 and not 0.100000001.
			const float target = static_cast< float >( value );
			for( int precision = 1; precision <= 9; ++precision ) {
				std::snprintf( buffer, sizeof( buffer ), "%.*g", precision, static_cast< double >( target ) );
				if( std::strtof( buffer, nullptr ) == target )
					break;
			}

			const char point = locale_point( );
			for( char& character : buffer )
				if( character == point )
					character = '.';
			return buffer;
		}

		std::snprintf( buffer, sizeof( buffer ), "%lld", static_cast< long long >( value ) );
		return buffer;
	}

	bool parse_config_number( setting_type_t type, const std::string& text, double& value ) {
		switch( type ) {
		case setting_type_t::toggle:
			if( text == "1" || text == "true" ) {
				value = 1.0;
				return true;
			}
			if( text == "0" || text == "false" ) {
				value = 0.0;
				return true;
			}
			return false;
		case setting_type_t::integer:
		case setting_type_t::key:
			return parse_integer( text, value );
		case setting_type_t::decimal:
			return parse_double( text, value ) && std::isfinite( static_cast< float >( value ) );
		default:
			return false;
		}
	}

}
