#include "loading/startup_film.h"

#include "cfg_text.h"
#include "config_file.h"
#include "ui_sounds.h"
#include "user_data.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace p2sr::startup_film {
	namespace {
		// a number in settings.ini; what isn't in it is at its default.
		double read_number( const std::string& settings, const char* name, setting_type_t type, double default_value ) {
			ini_document_t document{ };
			if( parse_ini( settings, settings_file_version, false, document ) == ini_parse_t::unusable )
				return default_value;

			double number = default_value;
			for( const ini_line_t& line : document.m_lines ) {
				double value{ };
				if( line.m_name == name && parse_config_number( type, line.m_value, value ) )
					number = value;
			}

			return number;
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
		const double film = read_number( settings, volume_setting, setting_type_t::integer, default_volume );
		return heard_volume( static_cast< std::int32_t >( std::clamp( film, 0.0, 100.0 ) ), game_volume( game_config ) );
	}

	// the game plays them as strong as their setting says, times its own volume.
	std::int32_t read_menu_volume( const std::string& settings, const std::string& game_config ) {
		if( read_number( settings, menu_sounds_setting, setting_type_t::toggle, 1.0 ) == 0.0 )
			return 0;

		const double volume = read_number( settings, menu_volume_setting, setting_type_t::decimal, default_menu_volume );
		return heard_volume( 100, static_cast< float >( std::clamp( volume, 0.0, 1.0 ) ) * game_volume( game_config ) );
	}

	bool plays( bool test_mode ) {
		return !test_mode || !os::environment_variable( test_variable ).empty( );
	}
}
