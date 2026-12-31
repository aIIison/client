#include "portal_funnel.h"

#include "callback.h"
#include "client.h"
#include "cvar_rows.h"
#include "report.h"

namespace p2sr::game_options {
	namespace {
		constexpr const char* cvar{ "sv_player_funnel_into_portals" };
	}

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

	// practice mode and a challenge mode run may switch the funnel off; a fullgame run has it on.
	void PortalFunnel::follow( ) {
		const game_state_t& state  = client( ).game_state( );
		funnel_t            funnel = funnel_now( value( ), client( ).mode( ), state.m_challenge_mode );

		// no run is on in the menu, and a coop guest plays with the host's value.
		const bool own_level = state.m_map[ 0 ] && state.m_coop_role != coop_role_t::guest;

		if( funnel == funnel_t::kept_on && !own_level )
			funnel = funnel_t::untouched;

		get< CvarRows >( ).set_funnel( funnel );
	}

	bool PortalFunnel::run_allowed( ) const {
		const game_state_t& state = client( ).game_state( );

		return !state.m_map[ 0 ] || funnel_run_allowed( state.m_challenge_mode );
	}

	// what the client asks for, and then what the game has: a value it doesn't take shows.
	void PortalFunnel::report( Report& report ) const {
		constexpr const char* words[]{ "untouched", "forced_off", "kept_on" };
		const auto            asked = static_cast< std::size_t >( get< CvarRows >( ).funnel( ) );

		report.state( "funnel_into_portals", words[ asked ] );

		// a coop guest can't tell what the host's game has.
		const bool guest = client( ).game_state( ).m_coop_role == coop_role_t::guest;
		float      value{ };

		if( !guest && client( ).variable_value( cvar, value ) )
			report.value( "game", static_cast< double >( value ) );
		else
			report.value( "game", "unknown" );
	}

	void PortalFunnel::on_map_loaded( const map_loaded_event_t& ) {
		follow( );
	}

	void PortalFunnel::on_level_start( const level_start_event_t& ) {
		follow( );
	}
}
