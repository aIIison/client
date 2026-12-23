#include "config_file.h"

#include "text.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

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

		// the byte order mark some editors put in front.
		std::size_t text_start( const std::string& text ) {
			return text.compare( 0, 3, "\xEF\xBB\xBF" ) == 0 ? 3 : 0;
		}

		// the line at position, without its end, and position moved to the next one.
		std::string next_line( const std::string& text, std::size_t& position ) {
			std::size_t end = text.find( '\n', position );
			if( end == std::string::npos )
				end = text.size( );

			std::string line = text.substr( position, end - position );
			position         = end + 1;

			return line;
		}

		// the name in a [section] line; empty when it isn't closed.
		std::string section_name( const std::string& line ) {
			return line.back( ) == ']' ? trim( line.substr( 1, line.size( ) - 2 ), blanks ) : std::string{ };
		}

		// a value as written after the '=', bare or quoted; why it can't be read, or null.
		const char* read_value( const std::string& raw, bool& quoted, std::string& value ) {
			quoted = !raw.empty( ) && raw[ 0 ] == '"';
			if( quoted )
				return unescape( raw, value ) ? nullptr : "text not closed, or a bad escape";

			if( raw.find( '"' ) != std::string::npos )
				return "a quote inside a bare value";

			value = raw;
			return nullptr;
		}

		// the number of a file's version line.
		bool read_version( bool quoted, const std::string& value, std::uint32_t& version ) {
			double number{ };
			if( quoted || !parse_integer( value, number ) || number < 1 )
				return false;

			version = static_cast< std::uint32_t >( number );
			return true;
		}
	}

	bool config_name_valid( const char* name ) noexcept {
		if( !name || !name[ 0 ] )
			return false;

		for( const char* character = name; *character; ++character ) {
			const char value = *character;

			const bool valid = ( value >= 'a' && value <= 'z' ) || ( value >= 'A' && value <= 'Z' ) ||
			                   ( value >= '0' && value <= '9' ) || value == '_' || value == '.' || value == '-';
			if( !valid )
				return false;
		}

		return true;
	}

	config_parse_t parse_config( const std::string& text, config_document_t& document ) {
		document = { 0, {} };

		std::size_t position = text_start( text );

		// keep reading after a bad line: a newer file's version decides
		// first, so it is left alone instead of being called corrupt.
		bool malformed{ };
		bool versioned{ };
		bool skipping{ };
		while( position <= text.size( ) ) {
			std::string line = next_line( text, position );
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
				const std::string section = section_name( line );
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

			config_line_t entry{ trim( line.substr( 0, equals ), blanks ), { }, false };
			if( !config_name_valid( entry.m_name.c_str( ) ) ||
			    read_value( trim( line.substr( equals + 1 ), blanks ), entry.m_quoted, entry.m_value ) ) {
				malformed = true;
				continue;
			}

			// the file's own version; version 1's profile line is ignored.
			if( entry.m_name == "version" ) {
				if( read_version( entry.m_quoted, entry.m_value, document.m_version ) )
					versioned = true;
				else
					malformed = true;

				continue;
			}

			if( skipping || entry.m_name == "profile" )
				continue;

			// a later line for a name replaces the earlier one.
			const auto same =
			    std::find_if( document.m_lines.begin( ), document.m_lines.end( ),
			                  [ & ]( const config_line_t& other ) { return other.m_name == entry.m_name; } );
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
			if( text == "1" || text == "true" || text == "on" ) {
				value = 1.0;
				return true;
			}

			if( text == "0" || text == "false" || text == "off" ) {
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

	bool normalize_place( std::string& place ) {
		std::string normal;
		bool        blank{ };

		for( const char character : place ) {
			if( character == ' ' || character == '\t' ) {
				blank = !normal.empty( );
				continue;
			}

			const bool valid = ( character >= 'a' && character <= 'z' ) || ( character >= 'A' && character <= 'Z' ) ||
			                   ( character >= '0' && character <= '9' ) || character == '_' || character == '.' ||
			                   character == '/' || character == '-';
			if( !valid )
				return false;

			if( blank )
				normal += ' ';

			normal += character;
			blank = false;
		}

		place = std::move( normal );
		return !place.empty( );
	}

	ini_parse_t parse_ini( const std::string& text, std::uint32_t newest, bool prefixed, ini_document_t& document ) {
		document = { 0, { }, {} };

		if( text.find( '\0' ) != std::string::npos )
			return ini_parse_t::unusable;

		std::size_t position = text_start( text );

		bool        versioned{ };
		std::string section;
		std::size_t number{ };
		while( position <= text.size( ) ) {
			const std::string line = trim( next_line( text, position ), " \t\r" );
			++number;

			if( line.empty( ) || line[ 0 ] == '#' || line[ 0 ] == ';' )
				continue;

			if( line[ 0 ] == '[' ) {
				const std::string name = section_name( line );
				if( !config_name_valid( name.c_str( ) ) ) {
					document.m_skipped.push_back( { number, "not a [section]" } );
					section.clear( );
					continue;
				}

				section = name;
				continue;
			}

			const std::size_t equals = line.find( '=' );
			if( equals == std::string::npos ) {
				document.m_skipped.push_back( { number, "no '='" } );
				continue;
			}

			ini_line_t        entry{ section, trim( line.substr( 0, equals ), blanks ), { }, { }, false };
			const std::size_t at = entry.m_name.find( '@' );
			if( at != std::string::npos ) {
				entry.m_place = entry.m_name.substr( at + 1 );
				entry.m_name  = trim( entry.m_name.substr( 0, at ), blanks );

				if( !normalize_place( entry.m_place ) ) {
					document.m_skipped.push_back( { number, "not a place after '@'" } );
					continue;
				}
			}

			if( prefixed && entry.m_name != "version" && !section.empty( ) && section != "client" )
				entry.m_name = section + "." + entry.m_name;

			if( !config_name_valid( entry.m_name.c_str( ) ) ) {
				document.m_skipped.push_back( { number, "not a setting name" } );
				continue;
			}

			const std::string raw = trim( line.substr( equals + 1 ), blanks );
			if( const char* problem = read_value( raw, entry.m_quoted, entry.m_value ) ) {
				document.m_skipped.push_back( { number, problem } );
				continue;
			}

			if( entry.m_name == "version" && entry.m_place.empty( ) ) {
				if( !versioned && read_version( entry.m_quoted, entry.m_value, document.m_version ) )
					versioned = true;
				else
					document.m_skipped.push_back( { number, "not a version" } );

				continue;
			}

			// a later line for a name and place replaces the earlier one.
			const auto same = std::find_if( document.m_lines.begin( ), document.m_lines.end( ),
			                                [ & ]( const ini_line_t& other ) {
				                                return other.m_name == entry.m_name && other.m_place == entry.m_place;
			                                } );

			if( same != document.m_lines.end( ) )
				*same = std::move( entry );
			else
				document.m_lines.push_back( std::move( entry ) );
		}

		if( !versioned )
			return ini_parse_t::unusable;

		return document.m_version > newest ? ini_parse_t::newer : ini_parse_t::parsed;
	}

	void append_ini_value( std::string& out, const std::string& value, bool quoted ) {
		if( quoted )
			escape( value, out );
		else
			out += value;
	}

	const char* toggle_word( bool on ) noexcept {
		return on ? "on" : "off";
	}

	std::string setting_comment( const setting_info_t& info ) {
		// one line: a label or description never breaks it.
		const auto sentence = []( const char* text, std::string& out ) {
			const std::string clean = trim( text ? text : "", " \t\r\n" );
			if( clean.empty( ) )
				return;

			for( const char character : clean )
				out += character == '\n' || character == '\r' || character == '\t' ? ' ' : character;

			if( out.back( ) != '.' && out.back( ) != '?' && out.back( ) != '!' )
				out += '.';

			out += ' ';
		};

		std::string comment;
		sentence( info.m_label, comment );
		sentence( info.m_description, comment );
		comment += "Default: ";

		switch( info.m_type ) {
		case setting_type_t::toggle:
			comment += toggle_word( info.m_default != 0.0 );
			break;
		case setting_type_t::integer:
		case setting_type_t::decimal:
			comment += format_config_number( info.m_type, info.m_default ) + " (" +
			           format_config_number( info.m_type, info.m_minimum ) + " to " +
			           format_config_number( info.m_type, info.m_maximum ) + ")";
			break;
		case setting_type_t::key:
			comment += format_config_number( info.m_type, info.m_default );
			break;
		case setting_type_t::text:
			escape( info.m_default_text ? info.m_default_text : "", comment );
			break;
		case setting_type_t::choice: {
			comment += info.m_default_text ? info.m_default_text : "";
			comment += " (";

			for( std::size_t index = 0; index < info.m_choice_count && info.m_choices[ index ].m_id; ++index )
				comment += std::string{ index ? ", " : "" } + info.m_choices[ index ].m_id;

			comment += ")";
			break;
		}
		}

		comment += '.';
		return comment;
	}

}
