#include "setting_binds.h"

#include "text.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstring>
#include <sstream>

// the keys that switch a Settings row, or a number between two values, as console commands.
namespace p2sr::settings {
	namespace {
		struct bind_name_t {
			bind_kind_t m_kind;
			const char* m_command;
			const char* m_label;
		};

		// each kind's name first, then the old ones a bind may still have.
		constexpr bind_name_t bind_names[]{
		    { bind_kind_t::toggle, toggle_command, "Toggle" },
		    { bind_kind_t::hold_on, hold_on_command, "On while held" },
		    { bind_kind_t::hold_off, hold_off_command, "Off while held" },
		    { bind_kind_t::values, switch_command, "Toggle" },
		    { bind_kind_t::hold_second, hold_second_command, "Second value while held" },
		    { bind_kind_t::hold_first, hold_first_command, "First value while held" },
		    { bind_kind_t::toggle, old_toggle_command, "Toggle" },
		    { bind_kind_t::hold_on, old_hold_on_command, "On while held" },
		};

		bool setting_character( char character ) noexcept {
			return std::isalnum( static_cast< unsigned char >( character ) ) || character == '_' || character == '.';
		}

		bool setting_word( const std::string& word ) noexcept {
			return !word.empty( ) && std::all_of( word.begin( ), word.end( ), setting_character );
		}
	}

	std::string value_text( double value ) {
		char        buffer[ 32 ];
		char* const last = buffer + sizeof( buffer );
		const auto  end  = std::to_chars( buffer, last, static_cast< float >( value ), std::chars_format::general ).ptr;

		return { buffer, end };
	}

	std::string value_pair( const value_pair_t& pair ) {
		return pair.m_name + " " + value_text( pair.m_first ) + " " + value_text( pair.m_second );
	}

	bool parse_value_pair( const std::string& setting, value_pair_t& pair ) {
		// exactly three words.
		std::istringstream words{ setting };
		std::string        name;
		std::string        first;
		std::string        second;
		std::string        more;
		if( !( words >> name >> first >> second ) || words >> more )
			return false;

		// a setting and two numbers.
		value_pair_t parsed{ };
		const bool   numbers = parse_decimal( first.c_str( ), parsed.m_first ) &&
		                     parse_decimal( second.c_str( ), parsed.m_second );
		if( !numbers || !setting_word( name ) )
			return false;

		parsed.m_name = name;
		pair          = parsed;

		return true;
	}

	double other_value( const value_pair_t& pair, double value ) noexcept {
		const double to_first  = std::fabs( value - pair.m_first );
		const double to_second = std::fabs( value - pair.m_second );

		return to_first <= to_second ? pair.m_second : pair.m_first;
	}

	bool press_value( bind_kind_t kind, const value_pair_t& pair, double value, bool pressed,
	                  double& result ) noexcept {
		switch( kind ) {
		case bind_kind_t::values:
			result = other_value( pair, value );
			return pressed;

		case bind_kind_t::hold_second:
			result = pressed ? pair.m_second : pair.m_first;
			return true;

		case bind_kind_t::hold_first:
			result = pressed ? pair.m_first : pair.m_second;
			return true;

		default:
			return false;
		}
	}

	std::string setting_bind( bind_kind_t kind, const char* setting ) {
		for( const bind_name_t& name : bind_names ) {
			if( name.m_kind == kind )
				return std::string{ name.m_command } + " " + ( setting ? setting : "" );
		}

		return { };
	}

	bool parse_setting_bind( const char* part, bind_kind_t& kind, std::string& setting ) {
		const std::string text = trim( part ? part : "" );
		for( const bind_name_t& name : bind_names ) {
			// is it this kind's command, and something after it?
			const std::size_t length = std::strlen( name.m_command );
			if( text.compare( 0, length, name.m_command ) != 0 || text.size( ) <= length + 1 || text[ length ] != ' ' )
				continue;

			// the setting, or a number's setting and values.
			std::string word = trim( text.substr( length + 1 ) );
			if( number_bind( name.m_kind ) ) {
				value_pair_t pair;
				if( !parse_value_pair( word, pair ) )
					return false;

				word = value_pair( pair );
			}
			else if( !setting_word( word ) ) {
				return false;
			}

			kind    = name.m_kind;
			setting = word;

			return true;
		}

		return false;
	}

	const char* bind_kind_label( bind_kind_t kind ) noexcept {
		for( const bind_name_t& name : bind_names ) {
			if( name.m_kind == kind )
				return name.m_label;
		}

		return "";
	}

	std::string values_label( bind_kind_t kind, const value_pair_t& pair ) {
		const std::string first  = value_text( pair.m_first );
		const std::string second = value_text( pair.m_second );

		switch( kind ) {
		case bind_kind_t::hold_second:
			return second + " while held, else " + first;

		case bind_kind_t::hold_first:
			return first + " while held, else " + second;

		default:
			return first + " / " + second;
		}
	}
}
