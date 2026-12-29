#include "load_screen_delays.h"

#include "bridge/command_watch.h"
#include "fixes.h"
#include "report.h"
#include "tier1/convar.h"

#include <cstdio>

namespace p2sr {

	bool format_cvar_command( const char* name, const char* value, char* out, std::size_t size ) noexcept {
		if( !name || !value || !out || !size )
			return false;

		const int written = std::snprintf( out, size, "%s %s", name, value );
		return written > 0 && static_cast< std::size_t >( written ) < size;
	}

	LoadScreenDelays::LoadScreenDelays( )
	    : Feature{ "load_screen_delays",
	               "skip the loading screen's fade-in and minimum time on map changes and restarts" } {
		row( "Loading", "Skip loading screen delays",
		     "Skips the loading screen's fade-in and minimum time, so map changes and restarts are quicker." );
		performance( "performance_loading" );
		goes_in( stage_t::first_frame );
		needs< Fixes >( );
	}

	LoadScreenDelays::~LoadScreenDelays( ) {
		remove( );
	}

	void LoadScreenDelays::install( ) {
		Fixes&                     fixes         = get< Fixes >( );
		sdk::IVEngineClient* const engine_client = fixes.interfaces( ).engine_client( );

		// all of them or none: with one missing, a part of the screen's waits would stay and the row
		// wouldn't say so.
		for( std::size_t index = 0; index < load_screen_delay_count; ++index ) {
			const char*  name = load_screen_delay_cvars[ index ];
			sdk::ConVar* cvar = fixes.commands( ).find_variable( name );

			if( !engine_client || !cvar ||
			    !fixes.commands( ).remove_flags( name, sdk::FCVAR_DEVELOPMENTONLY | sdk::FCVAR_HIDDEN ) ) {
				fail( "the loading screen's cvars weren't found" );
				return;
			}

			// keep what the game had.
			std::snprintf( m_original[ index ], max_cvar_value, "%s", cvar->GetString( ) );
		}

		m_engine_client = engine_client;
		listen< &LoadScreenDelays::on_map_loaded >( );
	}

	void LoadScreenDelays::remove( ) {
		if( m_engine_client && on( ) )
			set_all( false );

		m_engine_client = nullptr;
	}

	void LoadScreenDelays::set_enabled( bool on ) {
		set_all( on );
	}

	// nobody reaches the row while a level loads.
	void LoadScreenDelays::on_map_loaded( const map_loaded_event_t& ) {
		m_last_load = on( ) ? "skipped" : "stock";
	}

	void LoadScreenDelays::report( Report& report ) const {
		report.state( "load_screen_delays", state_word( ) );
		report.value( "last_load", m_last_load );
	}

	void LoadScreenDelays::set_all( bool zero ) noexcept {
		for( std::size_t index = 0; index < load_screen_delay_count; ++index ) {
			const char* value = zero ? "0" : m_original[ index ];
			char        command[ 96 ];

			if( format_cvar_command( load_screen_delay_cvars[ index ], value, command, sizeof( command ) ) )
				CommandWatch::run_now( m_engine_client, command );
		}
	}

}
