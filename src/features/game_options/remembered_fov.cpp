#include "remembered_fov.h"

#include <cmath>
#include <cstdio>

namespace p2sr::game_options {
	namespace {
		bool in_range( float fov ) noexcept {
			return fov >= remembered_fov_minimum && fov <= remembered_fov_maximum;
		}
	}

	bool RememberedFov::install( Config& config ) {
		remove( );
		setting_id_t setting = config.find( remembered_fov_setting );
		if( setting == invalid_setting ) {
			setting_info_t info{ };
			info.m_name        = remembered_fov_setting;
			info.m_owner       = "client";
			info.m_section     = "Video";
			info.m_label       = "Remembered field of view";
			info.m_description = "The field of view the client sets again when the game starts; 0 for none.";
			info.m_type        = setting_type_t::decimal;
			info.m_default     = 0.0;
			info.m_minimum     = 0.0;
			info.m_maximum     = remembered_fov_maximum;
			setting            = config.add( info );
		}
		if( setting == invalid_setting )
			return false;

		m_config  = &config;
		m_setting = setting;
		return true;
	}

	void RememberedFov::remove( ) noexcept {
		m_config  = nullptr;
		m_setting = invalid_setting;
	}

	float RememberedFov::remembered( ) const noexcept {
		if( !m_config )
			return 0.0f;

		const float fov = m_config->decimal( m_setting );
		return in_range( fov ) ? fov : 0.0f;
	}

	bool RememberedFov::restore_command( char* line, std::size_t size ) const {
		const float fov = remembered( );
		if( fov == 0.0f || !line || size == 0 )
			return false;

		const int written = std::snprintf( line, size, "cl_fov %g", fov );
		return written > 0 && static_cast< std::size_t >( written ) < size;
	}

	bool RememberedFov::remember( float fov ) {
		if( !m_config || !in_range( fov ) || std::fabs( fov - remembered( ) ) < 0.001f )
			return false;

		if( !m_config->set_decimal( m_setting, fov ) )
			return false;
		m_config->save( );
		return true;
	}
}
