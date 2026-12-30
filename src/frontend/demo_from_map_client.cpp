#include "demo_from_map.h"

#include "client.h"
#include "client_callbacks.h"

namespace p2sr {
	DemoFromMap::DemoFromMap( ) : SelfAdding{ "demo_from_map", stage_t::loading } {
	}

	void DemoFromMap::install( ) {
		sources_t sources{ };

		sources.m_events  = &events( );
		sources.m_state   = &client( ).game_state( );
		sources.m_context = &client( );
		sources.m_cvar    = engine_callback< &EngineBridge::cvar >;
		sources.m_run     = member_callback< &Client::run_command >;
		sources.m_failed  = component_callback< &DemoFromMap::list_problem >;

		if( !install( sources ) )
			fail( "there is no room for its frame listener" );
	}

	void DemoFromMap::list_problem( const char* why ) {
		client( ).require( false, why );
	}
}
