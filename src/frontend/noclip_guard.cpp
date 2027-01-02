#include "noclip_guard.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "run/run_mode.h"

#include <cstring>

namespace p2sr {

	NoclipGuard* NoclipGuard::m_instance{ };

	NoclipGuard::NoclipGuard( ) : SelfAdding{ "noclip_guard", stage_t::loading } {
	}

	void NoclipGuard::first_frame( ) {
		m_instance = this;

		if( !m_noclip.install( game( ).cvar( ), "noclip", &noclip ) )
			client( ).require( false, "the game's noclip couldn't be wrapped; it works in a Solo Co-op run, where cheats are on" );
	}

	void NoclipGuard::remove( ) {
		m_noclip.remove( );

		if( m_instance == this )
			m_instance = nullptr;
	}

	void NoclipGuard::noclip( const sdk::CCommand& command ) {
		const NoclipGuard* self = m_instance;
		if( !self )
			return;

		// landing is always fine: leaving Practice does it, already in Run mode.
		const bool lands = command.ArgC( ) > 1 && std::strcmp( command.Arg( 1 ), "0" ) == 0;

		if( lands || run_mode::require_practice( self->client( ).mode( ), "noclip" ) )
			self->m_noclip.call_original( command );
	}

}
