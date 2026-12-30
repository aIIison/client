#include "map_from_challenge.h"

#include "client.h"
#include "client_callbacks.h"

#include <string>

namespace p2sr {
	MapFromChallenge::MapFromChallenge( ) : SelfAdding{ "map_from_challenge", stage_t::loading } {
	}

	void MapFromChallenge::install( ) {
		sources_t sources{ };

		sources.m_events  = &events( );
		sources.m_state   = &client( ).game_state( );
		sources.m_context = &client( );
		sources.m_cvar    = engine_callback< &EngineBridge::cvar >;
		sources.m_run     = member_callback< &Client::run_command >;
		sources.m_failed  = component_callback< &MapFromChallenge::list_problem >;

		if( !install( sources ) )
			fail( "there is no room for its frame listener" );
	}

	void MapFromChallenge::list_problem( const char* why ) {
		client( ).require( false, ( std::string{ "map from challenge mode: " } + why ).c_str( ) );
	}
}
