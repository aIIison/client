#include "cvar_rows.h"

#include <cstdio>
#include <cstring>

namespace p2sr::game_options {
	CvarRows::~CvarRows( ) {
		remove( );
	}

	bool CvarRows::install( Config& config, const cvar_sources_t& sources ) {
		remove( );
		const auto add = [ & ]( const setting_info_t& info ) {
			const setting_id_t found = config.find( info.m_name );
			return found != invalid_setting ? found : config.add( info );
		};

		m_slow_walk  = add( { slow_walk_setting, "client", movement_section, "Slow walk",
		                      "Walks at Slow walk speed while its key is held.", setting_type_t::toggle, 0.0, 0.0, 0.0,
		                      nullptr } );
		m_slow_speed = add( { slow_speed_setting, "client", movement_section, "Slow walk speed",
		                      "How fast you move forward, back and sideways while the Slow walk key is held; 175 is "
		                      "the game's normal speed.",
		                      setting_type_t::integer, slow_walk_default, 0.0, slow_walk_normal, nullptr } );

		m_fullbright  = add( { fullbright_setting, "client", fullbright_section, "Fullbright",
		                       "Lights every surface a little, so dark rooms are easier "
		                        "to see.",
		                       setting_type_t::toggle, 0.0, 0.0, 0.0, nullptr } );
		m_brightness  = add( { brightness_setting, "client", fullbright_section, "Fullbright brightness",
		                       "How much light Fullbright adds to every surface.", setting_type_t::decimal,
		                       fullbright_default, 0.0, 1.0, nullptr } );
		const bool ok = m_slow_walk != invalid_setting && m_slow_speed != invalid_setting &&
		                m_fullbright != invalid_setting && m_brightness != invalid_setting &&
		                config.add_listener( &on_change, this );
		m_config    = &config;
		m_sources   = sources;
		m_installed = ok;
		// Slow walk was a switch before it became a held key: one
		// left on would walk slowly for good with no row to turn it off.
		if( ok && config.saved( m_slow_walk ) != 0.0 )
			config.set_toggle( m_slow_walk, false );
		return ok;
	}

	void CvarRows::remove( ) noexcept {
		if( m_installed && m_config )
			m_config->remove_listener( &on_change, this );
		m_installed = false;
		m_ready     = false;
		m_config    = nullptr;
	}

	void CvarRows::set_ready( ) {
		m_ready = true;
		refresh( true );
	}

	void CvarRows::level_started( ) {
		refresh( true );
	}

	void CvarRows::set_funnel_off( bool off ) {
		if( m_funnel_off == off )
			return;

		m_funnel_off = off;
		refresh( false );
	}

	void CvarRows::restore( ) {
		for( group_t* group : { &m_walk, &m_light, &m_funnel } )
			update( *group, false, 0.0f, false );
	}

	bool CvarRows::applied( const char* cvar ) const noexcept {
		for( const group_t* group : { &m_walk, &m_light, &m_funnel } ) {
			for( std::size_t index = 0; group->m_applied && index < group->m_count; ++index ) {
				if( cvar && std::strcmp( group->m_cvars[ index ], cvar ) == 0 )
					return true;
			}
		}

		return false;
	}

	void CvarRows::on_change( void* context, setting_id_t setting ) {
		auto& self = *static_cast< CvarRows* >( context );
		if( setting == self.m_slow_walk || setting == self.m_slow_speed || setting == self.m_fullbright ||
		    setting == self.m_brightness )
			self.refresh( false );
	}

	// every row's cvars: set while the row differs from the default, the
	// player's own value back otherwise. again: set what the rows hold once
	// more, as the game may have changed it.
	void CvarRows::refresh( bool again ) {
		if( !m_ready || !m_config )
			return;

		const int speed = m_config->integer( m_slow_speed );
		update( m_walk, m_config->toggle( m_slow_walk ) && speed < slow_walk_normal, static_cast< float >( speed ),
		        again );
		update( m_light, m_config->toggle( m_fullbright ), m_config->decimal( m_brightness ), again );
		update( m_funnel, m_funnel_off, 0.0f, again );
	}

	void CvarRows::update( group_t& group, bool wanted, float value, bool again ) {
		if( wanted ) {
			// the values the game has now are the player's own.
			if( !group.m_applied ) {
				for( std::size_t index = 0; index < group.m_count; ++index ) {
					if( !m_sources.m_read ||
					    !m_sources.m_read( m_sources.m_context, group.m_cvars[ index ], group.m_saved[ index ] ) )
						group.m_saved[ index ] = group.m_stock;
				}
			} else if( !again && group.m_sent == value ) {
				return;
			}

			group.m_applied = true;
			group.m_sent    = value;
			for( std::size_t index = 0; index < group.m_count; ++index )
				send( group.m_cvars[ index ], value );
		} else if( group.m_applied ) {
			group.m_applied = false;
			for( std::size_t index = 0; index < group.m_count; ++index )
				send( group.m_cvars[ index ], group.m_saved[ index ] );
		}
	}

	void CvarRows::send( const char* cvar, float value ) {
		char      line[ 96 ];
		const int written = std::snprintf( line, sizeof( line ), "%s %g", cvar, value );
		if( written > 0 && static_cast< std::size_t >( written ) < sizeof( line ) && m_sources.m_command )
			m_sources.m_command( m_sources.m_context, line );
	}
}
