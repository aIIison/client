#include "loading/startup_film.h"

#include "config_file.h"
#include "user_data.h"

#include <algorithm>

namespace p2sr::startup_film {
	std::int32_t read_volume( const std::string& settings ) {
		std::int32_t   volume = default_volume;
		ini_document_t document{ };
		if( parse_ini( settings, settings_file_version, false, document ) == ini_parse_t::unusable )
			return volume;

		for( const ini_line_t& line : document.m_lines ) {
			double value{ };

			if( line.m_name == volume_setting && parse_config_number( setting_type_t::integer, line.m_value, value ) )
				volume = static_cast< std::int32_t >( std::clamp( value, 0.0, 100.0 ) );
		}

		return volume;
	}

	bool plays( bool test_mode ) {
		return !test_mode || !os::environment_variable( test_variable ).empty( );
	}
}
