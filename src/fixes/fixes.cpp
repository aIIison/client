#include "fixes.h"

#include "client.h"

namespace p2sr {

	Fixes::Fixes( ) : SelfAdding{ "fixes", stage_t::first_frame } {
	}

	Fixes::~Fixes( ) {
		remove( );
	}

	void Fixes::install( ) {
		m_modules.refresh( );
		m_interfaces.connect( m_modules );

		// without the console the fixes still go in.
		client( ).require( m_commands.connect( m_interfaces.cvar( ) ),
		                   "performance fixes: the console couldn't be reached; p2sr_performance is missing" );
	}

	void Fixes::remove( ) {
		m_commands.disconnect( );
		m_interfaces.disconnect( );
	}

}
