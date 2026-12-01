#include "remembered_fov.h"

#include <cmath>
#include <cstdio>

namespace p2sr::game_options {
	namespace {
		bool in_range( const remembered_fov_t& range, float fov ) noexcept {
			return fov >= range.m_minimum && fov <= range.m_maximum;
		}
	}

	bool RememberedFov::install( Config& config, const remembered_fov_t& fov ) {
		remove( );
		setting_id_t setting = config.find( fov.m_setting );
		if( setting == invalid_setting ) {
			setting_info_t info{ };
			info.m_name        = fov.m_setting;
			info.m_owner       = "client";
			info.m_section     = "Video";
			info.m_label       = fov.m_label;
			info.m_description = "The value the client sets again when the game starts; 0 for none.";
			info.m_type        = setting_type_t::decimal;
			info.m_default     = 0.0;
			info.m_minimum     = 0.0;
			info.m_maximum     = fov.m_maximum;
			setting            = config.add( info );
		}
		if( setting == invalid_setting )
			return false;

		m_config  = &config;
		m_fov     = &fov;
		m_setting = setting;
		return true;
	}

	void RememberedFov::remove( ) noexcept {
		m_config  = nullptr;
		m_fov     = nullptr;
		m_setting = invalid_setting;
	}

	float RememberedFov::remembered( ) const noexcept {
		if( !m_config )
			return 0.0f;

		const float fov = m_config->decimal( m_setting );
		return in_range( *m_fov, fov ) ? fov : 0.0f;
	}

	bool RememberedFov::restore_command( char* line, std::size_t size ) const {
		const float fov = remembered( );
		if( fov == 0.0f || !line || size == 0 )
			return false;

		const int written = std::snprintf( line, size, "%s %g", m_fov->m_cvar, fov );
		return written > 0 && static_cast< std::size_t >( written ) < size;
	}

	bool RememberedFov::remember( float fov ) {
		if( !m_config || !in_range( *m_fov, fov ) || std::fabs( fov - remembered( ) ) < 0.001f )
			return false;

		if( !m_config->set_decimal( m_setting, fov ) )
			return false;
		m_config->save( );
		return true;
	}
}
