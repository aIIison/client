#include "loading/startup_film.h"

#include "config_file.h"

#include <algorithm>

namespace p2sr::startup_film {
	choice_t read_choice( const std::string& settings ) {
		choice_t       choice;
		ini_document_t document{ };
		if( parse_ini( settings, settings_file_version, false, document ) == ini_parse_t::unusable )
			return choice;

		for( const ini_line_t& line : document.m_lines ) {
			double value{ };

			if( line.m_name == toggle_setting && parse_config_number( setting_type_t::toggle, line.m_value, value ) )
				choice.m_on = value != 0.0;
			else if( line.m_name == volume_setting &&
			         parse_config_number( setting_type_t::integer, line.m_value, value ) )
				choice.m_volume = static_cast< std::int32_t >( std::clamp( value, 0.0, 100.0 ) );
		}

		return choice;
	}
}
