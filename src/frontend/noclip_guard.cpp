#include "noclip_guard.h"

#include "callback.h"

#include <cstring>

namespace p2sr {

	NoclipGuard* NoclipGuard::m_instance{ };

	NoclipGuard::~NoclipGuard( ) {
		remove( );
	}

	bool NoclipGuard::install( const sources_t& sources ) {
		remove( );

		m_sources  = sources;
		m_instance = this;

		return m_sources.m_events->add_listener< frame_event_t >( member_callback< &NoclipGuard::on_frame >, this );
	}

	void NoclipGuard::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		m_noclip.remove( );

		if( m_instance == this )
			m_instance = nullptr;

		m_sources = { };
	}

	bool NoclipGuard::hook( sdk::ICvar* cvar ) {
		if( m_noclip.install( cvar, "noclip", &noclip ) )
			return true;

		m_sources.m_failed(
		    m_sources.m_context,
		    "the game's noclip couldn't be wrapped; it works in a Solo Co-op run, where cheats are on" );

		return false;
	}

	void NoclipGuard::on_frame( const frame_event_t& ) {
		sdk::ICvar* cvar = m_sources.m_cvar( m_sources.m_context );
		if( !cvar )
			return;

		// the console is there: wrap the command, and stop looking.
		m_sources.m_events->remove_listener< frame_event_t >( member_callback< &NoclipGuard::on_frame >, this );
		hook( cvar );
	}

	void P2SR_CDECL NoclipGuard::noclip( const sdk::CCommand& command ) {
		const NoclipGuard* self = m_instance;
		if( !self )
			return;

		// landing is always fine: leaving Practice does it, already in Run mode.
		const bool lands = command.ArgC( ) > 1 && std::strcmp( command.Arg( 1 ), "0" ) == 0;

		if( lands || self->m_sources.m_allowed( self->m_sources.m_context ) )
			self->m_noclip.call_original( command );
	}

}
