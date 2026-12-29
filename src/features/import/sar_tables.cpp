#include "sar_tables.h"

#include "settings/setting_binds.h"
#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace p2sr::sar_import {
	const sar_cvar_t* find_sar_cvar( const std::string& name ) noexcept {
		// the name itself, else the longest prefix that covers it.
		const sar_cvar_t* best   = nullptr;
		std::size_t       length = 0;

		for( const sar_cvar_t& row : sar_cvars ) {
			const std::size_t size = std::strlen( row.m_cvar );
			if( row.m_cvar[ size - 1 ] != '*' ) {
				if( equal_without_case( name, row.m_cvar ) )
					return &row;

				continue;
			}

			if( size - 1 > length && starts_without_case( name.c_str( ), row.m_cvar, size - 1 ) ) {
				best   = &row;
				length = size - 1;
			}
		}

		return best;
	}

	bool sar_cvar_value( const sar_cvar_t& row, const std::string& value, const row_range_t& range, std::string& out ) {
		double     number{ };
		const bool numeric = parse_decimal( value, number );

		switch( row.m_map ) {
		case value_map_t::toggle:
			if( !numeric )
				return false;

			out = number != 0.0 ? "1" : "0";
			return true;

		case value_map_t::positive:
			if( !numeric || number < 0.0 )
				return false;

			out = number > 0.0 ? "1" : "0";
			return true;

		case value_map_t::fast_load:
			out = equal_without_case( value, "none" ) || ( numeric && number == 0.0 ) ? "0" : "1";

			return true;

		case value_map_t::positive_number:
			if( !numeric || number <= 0.0 )
				return false;

			number = std::clamp( number, range.m_minimum, range.m_maximum );
			out    = settings::value_text( range.m_whole ? std::round( number ) : number );

			return true;

		case value_map_t::choice:
			// the pair that is written like the value, or is the same number.
			for( std::size_t index = 0; index < row.m_value_count; ++index ) {
				const sar_value_t& pair = row.m_values[ index ];
				double             listed{ };

				const bool same_number = numeric && parse_decimal( pair.m_sar, listed ) && listed == number;

				if( same_number || equal_without_case( value, pair.m_sar ) ) {
					out = pair.m_row;
					return true;
				}
			}

			return false;

		case value_map_t::skip:
			break;
		}

		return false;
	}

	const char* client_key_label( const std::string& command ) noexcept {
		for( const client_key_t& key : client_keys ) {
			if( command == key.m_command )
				return key.m_label;
		}

		return nullptr;
	}

	const char* find_client_command( const std::string& command ) noexcept {
		for( const client_command_t& known : client_commands ) {
			if( equal_without_case( command, known.m_command ) )
				return known.m_client;
		}

		return nullptr;
	}

	bool part_of_restart( const std::string& command ) noexcept {
		return equal_without_case( command, "stop" ) || equal_without_case( command, "sar_speedrun_reset" );
	}

	const srconfigs_alias_t* find_srconfigs_alias( const std::string& word ) noexcept {
		for( const srconfigs_alias_t& alias : srconfigs_aliases ) {
			if( equal_without_case( word, alias.m_word ) )
				return &alias;
		}

		return nullptr;
	}
}
