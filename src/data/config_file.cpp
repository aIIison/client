#include "config_file.h"

#include "text.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

// reading and writing the text of the settings files: values, names, places, whole documents and the
// comment above a setting.

namespace p2sr {

	namespace {
		// the blanks around names, values and sections.
		constexpr const char* blanks = " \t";

		// the most digits a whole number has (INT_MIN and INT_MAX have ten).
		constexpr std::size_t max_digits{ 10 };

		// what names and places are made of.
		bool name_character( char character ) noexcept {
			return letter_or_digit( character ) || character == '_' || character == '.' || character == '-';
		}

		// a comment line, or nothing at all.
		bool skipped_line( const std::string& line ) noexcept {
			return line.empty( ) || line[ 0 ] == '#' || line[ 0 ] == ';';
		}

		bool parse_integer( const std::string& text, double& value ) {
			// a sign may come first, then it needs digits.
			const bool        sign  = !text.empty( ) && ( text[ 0 ] == '-' || text[ 0 ] == '+' );
			const std::size_t first = sign ? 1 : 0;
			if( first == text.size( ) || text.size( ) - first > max_digits )
				return false;

			for( std::size_t index = first; index < text.size( ); ++index )
				if( !decimal_digit( text[ index ] ) )
					return false;

			// it has to fit an int.
			const long long parsed = std::strtoll( text.c_str( ), nullptr, 10 );
			if( parsed < INT_MIN || parsed > INT_MAX )
				return false;

			value = static_cast< double >( parsed );
			return true;
		}

		// text in quotes, with the characters a line can't hold escaped.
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
				// the closing quote has to be the last character.
				const char character = text[ index ];
				if( character == '"' )
					return index + 1 == text.size( );

				if( character != '\\' ) {
					value += character;
					continue;
				}

				// a backslash: the next character says what is meant.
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

			// never closed.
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

		// a choice's id as a value line has it: in quotes when it isn't a plain word, so none can end the line it is on.
		void append_choice( std::string& out, const char* id ) {
			append_ini_value( out, id ? id : "", !config_name_valid( id ) );
		}

		// text as a sentence on one line, whatever line breaks it has, with a space after it.
		void append_sentence( std::string& out, const char* text ) {
			const std::string clean = trim( text ? text : "", " \t\r\n" );
			if( clean.empty( ) )
				return;

			for( const char character : clean ) {
				const bool blank = character == '\n' || character == '\r' || character == '\t';
				out += blank ? ' ' : character;
			}

			// it ends like a sentence.
			if( out.back( ) != '.' && out.back( ) != '?' && out.back( ) != '!' )
				out += '.';

			out += ' ';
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

		for( const char* character = name; *character; ++character )
			if( !name_character( *character ) )
				return false;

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
			if( skipped_line( line ) )
				continue;

			// not a text file?
			if( line.find( '\0' ) != std::string::npos ) {
				malformed = true;
				continue;
			}

			// a version 1 profile section: [shared] and [challenge_mode] keep
			// their values, [fullgame] and [practice] are skipped.
			if( line[ 0 ] == '[' ) {
				const std::string section = section_name( line );
				const bool        used    = section == "shared" || section == "challenge_mode";

				skipping  = section == "fullgame" || section == "practice";
				malformed = malformed || ( !skipping && !used );

				continue;
			}

			// everything else is name = value.
			const std::size_t equals = line.find( '=' );
			if( equals == std::string::npos ) {
				malformed = true;
				continue;
			}

			config_line_t entry{ };
			entry.m_name = trim( line.substr( 0, equals ), blanks );

			const std::string raw     = trim( line.substr( equals + 1 ), blanks );
			const char*       problem = read_value( raw, entry.m_quoted, entry.m_value );
			if( problem || !config_name_valid( entry.m_name.c_str( ) ) ) {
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

			// a skipped section's values go with it.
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
			// blanks in front are dropped, and so are those at the end.
			if( character == ' ' || character == '\t' ) {
				blank = !normal.empty( );
				continue;
			}

			if( !name_character( character ) && character != '/' )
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

		// not a text file?
		if( text.find( '\0' ) != std::string::npos )
			return ini_parse_t::unusable;

		std::size_t position = text_start( text );
		std::size_t number{ };  // the line's, from 1
		std::string section;    // the one being read
		bool        versioned{ };

		while( position <= text.size( ) ) {
			const std::string line = trim( next_line( text, position ), " \t\r" );
			++number;

			if( skipped_line( line ) )
				continue;

			// a section: what follows belongs to it.
			if( line[ 0 ] == '[' ) {
				section = section_name( line );

				if( !config_name_valid( section.c_str( ) ) ) {
					document.m_skipped.push_back( { number, "not a [section]" } );
					section.clear( );
				}

				continue;
			}

			// everything else is name = value.
			const std::size_t equals = line.find( '=' );
			if( equals == std::string::npos ) {
				document.m_skipped.push_back( { number, "no '='" } );
				continue;
			}

			ini_line_t entry{ };
			entry.m_section = section;
			entry.m_name    = trim( line.substr( 0, equals ), blanks );

			// name @ place: a value for one place only.
			const std::size_t at = entry.m_name.find( '@' );
			if( at != std::string::npos ) {
				entry.m_place = entry.m_name.substr( at + 1 );
				entry.m_name  = trim( entry.m_name.substr( 0, at ), blanks );

				if( !normalize_place( entry.m_place ) ) {
					document.m_skipped.push_back( { number, "not a place after '@'" } );
					continue;
				}
			}

			// in state.ini the section is part of the name.
			const bool named_section = !section.empty( ) && section != "client";
			if( prefixed && named_section && entry.m_name != "version" )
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

			// the file's own version, once.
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
		std::string comment;
		append_sentence( comment, info.m_label );
		append_sentence( comment, info.m_description );

		// the default, and the values it takes.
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
		case setting_type_t::choice:
			append_choice( comment, info.m_default_text );
			comment += " (";

			for( std::size_t index = 0; index < info.m_choice_count && info.m_choices[ index ].m_id; ++index ) {
				comment += index ? ", " : "";
				append_choice( comment, info.m_choices[ index ].m_id );
			}

			comment += ")";
			break;
		}

		comment += '.';
		return comment;
	}
}
