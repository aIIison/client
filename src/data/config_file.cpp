#include "config_file.h"

#include "text.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace p2sr {

	namespace {
		// the blanks around names, values and sections.
		constexpr const char* blanks = " \t";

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

	config_parse_t parse_config( const std::string& text, config_document_t& document ) {
		document = { 0, {} };

		std::size_t position = 0;
		if( text.compare( 0, 3, "\xEF\xBB\xBF" ) == 0 )
			position = 3;

		// keep reading after a bad line: a newer file's version decides
		// first, so it is left alone instead of being called corrupt.
		bool malformed{ };
		bool versioned{ };
		bool skipping{ };
		while( position <= text.size( ) ) {
			std::size_t end = text.find( '\n', position );
			if( end == std::string::npos )
				end = text.size( );

			std::string line = text.substr( position, end - position );
			position         = end + 1;
			if( !line.empty( ) && line.back( ) == '\r' )
				line.pop_back( );
			line = trim( line, blanks );
			if( line.empty( ) || line[ 0 ] == '#' || line[ 0 ] == ';' )
				continue;

			if( line.find( '\0' ) != std::string::npos ) {
				malformed = true;
				continue;
			}

			// a version 1 profile section: [shared] and [challenge_mode] keep
			// their values, [fullgame] and [practice] are skipped.
			if( line[ 0 ] == '[' ) {
				const std::string section = line.back( ) == ']' ? trim( line.substr( 1, line.size( ) - 2 ), blanks ) : std::string{ };
				skipping                  = section == "fullgame" || section == "practice";
				if( !skipping && section != "shared" && section != "challenge_mode" )
					malformed = true;
				continue;
			}

			const std::size_t equals = line.find( '=' );
			if( equals == std::string::npos ) {
				malformed = true;
				continue;
			}

			config_line_t     entry{ trim( line.substr( 0, equals ), blanks ), { }, false };
			const std::string raw = trim( line.substr( equals + 1 ), blanks );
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

			// the file's own version; version 1's profile line is ignored.
			if( entry.m_name == "version" ) {
				double version{ };
				if( !entry.m_quoted && parse_integer( entry.m_value, version ) && version >= 1 ) {
					document.m_version = static_cast< std::uint32_t >( version );
					versioned          = true;
				} else {
					malformed = true;
				}
				continue;
			}
			if( skipping || entry.m_name == "profile" )
				continue;

			// a later line for a name replaces the earlier one.
			const auto same = std::find_if( document.m_lines.begin( ), document.m_lines.end( ), [ & ]( const config_line_t& other ) {
				return other.m_name == entry.m_name;
			} );
			if( same != document.m_lines.end( ) )
				*same = std::move( entry );
			else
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
		text += "# edit it while the game is closed. Text is in double quotes.\n";
		text += "version = " + std::to_string( document.m_version ) + "\n\n";
		for( const config_line_t& line : document.m_lines ) {
			text += line.m_name;
			text += " = ";
			if( line.m_quoted )
				escape( line.m_value, text );
			else
				text += line.m_value;
			text += '\n';
		}

		return text;
	}

	std::string format_config_number( setting_type_t type, double value ) {
		if( type == setting_type_t::decimal )
			return format_decimal( static_cast< float >( value ) );

		char buffer[ 64 ]{ };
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
			return parse_decimal( text, value ) && std::isfinite( static_cast< float >( value ) );
		default:
			return false;
		}
	}

}
