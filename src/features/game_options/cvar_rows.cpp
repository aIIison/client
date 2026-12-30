#include "cvar_rows.h"

#include "callback.h"
#include "client.h"
#include "find_or_add.h"
#include "kept_options.h"
#include "report.h"

#include <cstdio>
#include <cstring>

// the settings behind the rows, and the cvars each sets and puts back.
namespace p2sr::game_options {
	CvarRows::CvarRows( ) : SelfAdding{ "cvar_rows", stage_t::settings } {
		after< KeptOptions >( );
	}

	CvarRows::~CvarRows( ) {
		remove( );
	}

	// -- adding the rows --

	// nothing is sent to the game before its first frame.
	void CvarRows::install( ) {
		cvar_sources_t sources{ };
		sources.m_context = &client( );
		sources.m_read    = member_callback< &Client::variable_value >;
		sources.m_command = member_callback< &Client::run_command >;

		if( !install( config( ), sources ) )
			fail( "slow walk and fullbright: the config refused a row's setting" );

		listen< &CvarRows::on_level_start >( );
	}

	void CvarRows::first_frame( ) {
		set_ready( );
	}

	bool CvarRows::install( Config& config, const cvar_sources_t& sources ) {
		remove( );

		// Slow walk and its speed, under Movement on Keys & mouse.
		setting_info_t walk{ };
		walk.m_name        = slow_walk_setting;
		walk.m_owner       = "client";
		walk.m_section     = movement_section;
		walk.m_label       = "Slow walk";
		walk.m_description = "Walks at Slow walk speed while its key is held.";
		walk.m_type        = setting_type_t::toggle;
		m_slow_walk        = find_or_add( config, walk );

		setting_info_t speed{ };
		speed.m_name        = slow_speed_setting;
		speed.m_owner       = "client";
		speed.m_section     = movement_section;
		speed.m_label       = "Slow walk speed";
		speed.m_description = "How fast you walk while the Slow walk key is down. 175 is the game's normal speed.";
		speed.m_type        = setting_type_t::integer;
		speed.m_default     = slow_walk_default;
		speed.m_maximum     = walk_speed;  // slow walk can only go slower
		m_slow_speed        = find_or_add( config, speed );

		// Fullbright and its brightness, under Quality on Video.
		setting_info_t light{ };
		light.m_name        = fullbright_setting;
		light.m_owner       = "client";
		light.m_section     = fullbright_section;
		light.m_label       = "Fullbright";
		light.m_description = "Lights dark rooms a little. Allowed in runs.";
		light.m_type        = setting_type_t::toggle;
		m_fullbright        = find_or_add( config, light );

		setting_info_t brightness{ };
		brightness.m_name        = brightness_setting;
		brightness.m_owner       = "client";
		brightness.m_section     = fullbright_section;
		brightness.m_label       = "Fullbright brightness";
		brightness.m_description = "How much light it adds.";
		brightness.m_type        = setting_type_t::decimal;
		brightness.m_default     = fullbright_default;
		brightness.m_maximum     = 1.0;
		m_brightness             = find_or_add( config, brightness );

		// all four, or none acts.
		const bool walks  = m_slow_walk != invalid_setting && m_slow_speed != invalid_setting;
		const bool lights = m_fullbright != invalid_setting && m_brightness != invalid_setting;
		m_config          = &config;
		m_sources         = sources;
		m_installed       = walks && lights && config.add_listener( member_callback< &CvarRows::on_change >, this );
		if( !m_installed )
			return false;

		// Slow walk was a switch before it became a held key: one left on would walk slowly for good with
		// no row to turn it off.
		if( config.saved( m_slow_walk ) != 0.0 )
			config.set_toggle( m_slow_walk, false );

		return true;
	}

	void CvarRows::remove( ) noexcept {
		if( m_installed && m_config )
			m_config->remove_listener( member_callback< &CvarRows::on_change >, this );

		m_installed = false;
		m_ready     = false;
		m_config    = nullptr;
	}

	// -- when the rows act --

	void CvarRows::set_ready( ) {
		m_ready = true;
		refresh( true );
	}

	void CvarRows::on_level_start( const level_start_event_t& ) {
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

	void CvarRows::report( Report& report ) const {
		report.state( "slow_walk", m_walk.m_applied ? "on" : "off" );
		report.value( "speed", m_walk.m_applied ? m_walk.m_sent : walk_speed );

		report.state( "fullbright", m_light.m_applied ? "on" : "off" );
		report.value( "brightness", m_light.m_applied ? m_light.m_sent : 0.0f );
	}

	void CvarRows::on_change( setting_id_t setting ) {
		if( own( setting ) )
			refresh( false );
	}

	bool CvarRows::own( setting_id_t setting ) const noexcept {
		return setting == m_slow_walk || setting == m_slow_speed || setting == m_fullbright || setting == m_brightness;
	}

	// -- the game's cvars --

	void CvarRows::refresh( bool again ) {
		if( !m_ready || !m_config )
			return;

		const int  speed = m_config->integer( m_slow_speed );
		const bool walk  = m_config->toggle( m_slow_walk ) && static_cast< float >( speed ) < walk_speed;
		update( m_walk, walk, static_cast< float >( speed ), again );
		update( m_light, m_config->toggle( m_fullbright ), m_config->decimal( m_brightness ), again );
		update( m_funnel, m_funnel_off, 0.0f, again );
	}

	void CvarRows::update( group_t& group, bool wanted, float value, bool again ) {
		// off: the player's own values come back.
		if( !wanted ) {
			for( std::size_t index = 0; group.m_applied && index < group.m_count; ++index )
				send( group.m_cvars[ index ], group.m_saved[ index ] );

			group.m_applied = false;
			return;
		}

		if( !group.m_applied )
			read_saved( group );
		else if( !again && group.m_sent == value )
			return;

		group.m_applied = true;
		group.m_sent    = value;
		for( std::size_t index = 0; index < group.m_count; ++index )
			send( group.m_cvars[ index ], value );
	}

	// the values the game has now are the player's own.
	void CvarRows::read_saved( group_t& group ) const {
		for( std::size_t index = 0; index < group.m_count; ++index ) {
			const char* cvar  = group.m_cvars[ index ];
			float&      saved = group.m_saved[ index ];
			if( !m_sources.m_read || !m_sources.m_read( m_sources.m_context, cvar, saved ) )
				saved = group.m_stock;
		}
	}

	void CvarRows::send( const char* cvar, float value ) {
		char       line[ 96 ];
		const int  written = std::snprintf( line, sizeof( line ), "%s %g", cvar, value );
		const bool whole   = written > 0 && static_cast< std::size_t >( written ) < sizeof( line );
		if( whole && m_sources.m_command )
			m_sources.m_command( m_sources.m_context, line );
	}
}
