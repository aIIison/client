#include "loading/load_delay.h"

#include "challenge_mode/cm_model.h"
#include "client.h"
#include "console.h"

#include <chrono>
#include <thread>

namespace p2sr {

	LoadDelay::LoadDelay( )
	    : Feature{ "load_delay",
	               "wait this many milliseconds at the end of every load before the game goes on, as SAR's "
	               "sar_load_delay does; coop runners use it to set where Bridge Testing's ball cycle is when they "
	               "start" } {
		row( "Coop", "Load delay", "Milliseconds to wait at the end of every coop load, 0 for none." );
		range( 0, 5000, 0 );
	}

	void LoadDelay::install( ) {
		listen< &LoadDelay::on_map_loaded >( );
	}

	// did the bridge hook the map loads it waits in?
	void LoadDelay::first_frame( ) {
		if( !events( ).available( event_t::map_loaded ) )
			client( ).feature_failed( which( ),
			                          "the engine bridge hears no map loads (LevelInitPostEntity isn't hooked)" );
	}

	// this runs inside the engine's end of the load, so the next frame's game time takes the wait in as SAR's does
	// (docs/re/engine_events.md).
	void LoadDelay::on_map_loaded( const map_loaded_event_t& event ) {
		const bool coop = cm::coop_map( event.m_map ) || client( ).game_state( ).m_coop_role != coop_role_t::none;

		if( !coop )
			return;

		console_detail( "[p2sr] load delay: waiting %d ms at the end of the load\n", value( ) );
		std::this_thread::sleep_for( std::chrono::milliseconds{ value( ) } );
	}
}
