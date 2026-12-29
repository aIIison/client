#include "portal_funnel.h"

#include "callback.h"
#include "client.h"
#include "cvar_rows.h"
#include "report.h"

namespace p2sr::game_options {

	PortalFunnel::PortalFunnel( )
	    : Feature{ "funnel_into_portals",
	               "the game's own help that eases the player into a portal they walk toward "
	               "(sv_player_funnel_into_portals); off, they must line up; switching it off changes gameplay, so "
	               "runs keep it on" } {
		row( CvarRows::movement_section, "Funnel into portals",
		     "Eases you into a portal you walk toward. Always on in a full game run." );
		practice_only( );
	}

	// off is what it acts on, so it hears both events then too.
	void PortalFunnel::install( ) {
		const bool listening =
		    events( ).add_listener< map_loaded_event_t >( member_callback< &PortalFunnel::on_map_loaded >, this ) &&
		    events( ).add_listener< level_start_event_t >( member_callback< &PortalFunnel::on_level_start >, this );

		if( !listening )
			fail( "there is no room for its listeners" );
	}

	// practice mode and a challenge mode run may switch the funnel off; a fullgame run keeps the game's.
	void PortalFunnel::follow( ) {
		const bool challenge = client( ).game_state( ).m_challenge_mode;

		get< CvarRows >( ).set_funnel_off( funnel_off( value( ), client( ).mode( ), challenge ) );
	}

	bool PortalFunnel::run_allowed( ) const {
		const game_state_t& state = client( ).game_state( );

		return !state.m_map[ 0 ] || funnel_run_allowed( state.m_challenge_mode );
	}

	void PortalFunnel::report( Report& report ) const {
		const bool forced_off = client( ).settings( ).m_cvar_rows.applied( "sv_player_funnel_into_portals" );

		report.state( "funnel_into_portals", forced_off ? "forced_off" : "stock" );
	}

	void PortalFunnel::on_map_loaded( const map_loaded_event_t& ) {
		follow( );
	}

	void PortalFunnel::on_level_start( const level_start_event_t& ) {
		follow( );
	}
}
