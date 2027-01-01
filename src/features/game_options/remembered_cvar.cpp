#include "remembered_cvar.h"

#include "find_or_add.h"

#include <cmath>
#include <cstdio>

// one game option the client keeps in a setting of its own.
namespace p2sr::game_options {
	namespace {
		bool in_range( const remembered_cvar_t& range, float value ) noexcept {
			return value >= range.m_minimum && value <= range.m_maximum;
		}
	}

	bool RememberedCvar::install( Config& config, const remembered_cvar_t& option ) {
		remove( );

		// a setting with a '.' in its name: no screen lists it.
		setting_info_t info{ };
		info.m_name        = option.m_setting;
		info.m_owner       = "client";
		info.m_section     = "Display";
		info.m_label       = option.m_label;
		info.m_description = "The value the client sets again when the game starts.";
		info.m_type        = setting_type_t::decimal;
		info.m_default     = option.m_none;
		info.m_minimum     = option.m_none;
		info.m_maximum     = option.m_maximum;

		const setting_id_t setting = find_or_add( config, info );

		if( setting == invalid_setting )
			return false;

		m_config  = &config;
		m_option  = &option;
		m_setting = setting;

		return true;
	}

	void RememberedCvar::remove( ) noexcept {
		m_config  = nullptr;
		m_option  = nullptr;
		m_setting = invalid_setting;
	}

	float RememberedCvar::remembered( ) const noexcept {
		if( !m_config )
			return 0.0f;

		const float value = m_config->decimal( m_setting );
		return in_range( *m_option, value ) ? value : m_option->m_none;
	}

	bool RememberedCvar::restore_command( char* line, std::size_t size ) const {
		if( !m_option || !line || size == 0 )
			return false;

		// is there one to set?
		const float value = remembered( );
		if( !in_range( *m_option, value ) )
			return false;

		const int written = std::snprintf( line, size, "%s %g", m_option->m_cvar, value );
		return written > 0 && static_cast< std::size_t >( written ) < size;
	}

	bool RememberedCvar::remember( float value ) {
		if( !m_config || m_config->overridden( m_setting ) || !in_range( *m_option, value ) )
			return false;

		if( std::fabs( value - remembered( ) ) < 0.001f )
			return false;

		return m_config->set_decimal( m_setting, value );
	}
}
