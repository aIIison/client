#include "menu_sounds.h"

#include "text.h"

#include <cstring>

namespace p2sr::settings {

	MenuSounds::~MenuSounds( ) {
		remove( );
	}

	bool MenuSounds::install( Config& config, UiSounds& sounds ) {
		remove( );
		m_config = &config;
		m_sounds = &sounds;

		setting_info_t enabled{ };
		enabled.m_name        = enabled_setting;
		enabled.m_owner       = "client";
		enabled.m_section     = "Audio";
		enabled.m_label       = "Menu sounds";
		enabled.m_description = "The client's menus play the game's own UI sounds.";
		enabled.m_type        = setting_type_t::toggle;
		enabled.m_default     = 1.0;
		m_enabled             = config.add( enabled );

		setting_info_t volume{ };
		volume.m_name        = volume_setting;
		volume.m_owner       = "client";
		volume.m_section     = "Audio";
		volume.m_label       = "Menu sound volume";
		volume.m_description = "How loud the menu sounds are, on top of the master volume.";
		volume.m_type        = setting_type_t::decimal;
		volume.m_default     = default_volume;
		volume.m_maximum     = 1.0;
		m_volume             = config.add( volume );

		if( m_enabled == invalid_setting || m_volume == invalid_setting || !config.add_listener( &on_change, this ) ) {
			remove( );
			return false;
		}

		apply( );

		return true;
	}

	void MenuSounds::remove( ) {
		if( m_config )
			m_config->remove_listener( &on_change, this );

		m_config  = nullptr;
		m_sounds  = nullptr;
		m_enabled = invalid_setting;
		m_volume  = invalid_setting;
	}

	bool MenuSounds::value( const char* name, float& value ) const {
		if( !m_config || !name )
			return false;
		if( std::strcmp( name, enabled_command ) == 0 ) {
			value = m_config->toggle( m_enabled ) ? 1.0f : 0.0f;
			return true;
		}

		if( std::strcmp( name, volume_command ) != 0 )
			return false;

		value = m_config->decimal( m_volume );
		return true;
	}

	bool MenuSounds::set( const char* name, const char* text ) {
		double number{ };
		if( !m_config || !name || !text || !parse_decimal( text, number ) )
			return false;

		bool changed{ };
		if( std::strcmp( name, enabled_command ) == 0 )
			changed = m_config->set_toggle( m_enabled, number != 0.0 );
		else if( std::strcmp( name, volume_command ) == 0 )
			changed = m_config->set_decimal( m_volume, static_cast< float >( number < 0.0   ? 0.0
			                                                                 : number > 1.0 ? 1.0
			                                                                                : number ) );

		return changed;
	}

	void MenuSounds::on_change( void* context, setting_id_t setting ) {
		auto& self = *static_cast< MenuSounds* >( context );
		if( setting == self.m_enabled || setting == self.m_volume )
			self.apply( );
	}

	void MenuSounds::apply( ) {
		if( !m_config || !m_sounds )
			return;

		m_sounds->set_enabled( m_config->toggle( m_enabled ) );
		m_sounds->set_volume( m_config->decimal( m_volume ) );
	}
}
