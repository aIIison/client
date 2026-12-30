#include "noclip_guard.h"

#include "client.h"
#include "client_callbacks.h"
#include "run/run_mode.h"

namespace p2sr {
	NoclipGuard::NoclipGuard( ) : SelfAdding{ "noclip_guard", stage_t::loading } {
	}

	void NoclipGuard::install( ) {
		sources_t sources{ };

		sources.m_events  = &events( );
		sources.m_context = &client( );
		sources.m_cvar    = engine_callback< &EngineBridge::cvar >;
		sources.m_allowed = component_callback< &NoclipGuard::may_fly >;
		sources.m_failed  = component_callback< &NoclipGuard::list_problem >;

		if( !install( sources ) )
			fail( "there is no room for its frame listener" );
	}

	bool NoclipGuard::may_fly( ) const {
		return run_mode::require_practice( client( ).mode( ), "noclip" );
	}

	void NoclipGuard::list_problem( const char* why ) {
		client( ).require( false, why );
	}
}
