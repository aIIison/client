#include "fixes.h"

#include "client.h"

namespace p2sr {

	const char* effect_word( bool wanted, bool in_effect, bool lost, const char* idle ) noexcept {
		if( in_effect )
			return wanted ? "on" : "still_on";

		if( lost )
			return "unknown";

		return wanted ? "failed" : idle;
	}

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
