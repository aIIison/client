#include "loading/startup_film.h"

#include "cfg_text.h"
#include "config_file.h"
#include "user_data.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace p2sr::startup_film {
	namespace {
		std::int32_t film_volume( const std::string& settings ) {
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

		// the game writes a value below 1 without its 0: volume ".5".
		float game_volume( const std::string& game_config ) {
			float volume = 1.0f;
			for( const cfg_command_t& command : split_cfg( game_config ) )
				if( command.m_words.size( ) == 2 && command.m_words[ 0 ] == master_volume )
					volume = std::strtof( command.m_words[ 1 ].c_str( ), nullptr );

			return volume;
		}
	}

	// the film's program squares its percent, as a slider says how loud something seems. the game's volume is how strong
	// its sounds are, so its root goes in here.
	std::int32_t heard_volume( std::int32_t film, float master ) noexcept {
		const float strength = std::sqrt( std::clamp( master, 0.0f, 1.0f ) );
		return static_cast< std::int32_t >( std::lround( static_cast< float >( film ) * strength ) );
	}

	std::int32_t read_volume( const std::string& settings, const std::string& game_config ) {
		return heard_volume( film_volume( settings ), game_volume( game_config ) );
	}

	bool plays( bool test_mode ) {
		return !test_mode || !os::environment_variable( test_variable ).empty( );
	}
}
