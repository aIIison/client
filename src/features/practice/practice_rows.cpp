#include "practice_rows.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client/settings_part.h"
#include "core_start.h"
#include "fps/multicore.h"
#include "fps/partner_view.h"
#include "fps/projected_shadow_cache.h"
#include "fps/shadow_depth_reuse.h"
#include "loading/game_restart.h"
#include "loading/instant_launch.h"
#include "practice.h"
#include "savestates/savestates.h"
#include "visuals/splitscreen_fullscreen.h"

#include <cstdio>
#include <string>

namespace p2sr::practice {

	Teleports::Teleports( ) : Feature{ "teleports", "bookmark positions and teleport back to them" } {
		practice_only( );
		needs< Practice >( );
	}

	Noclip::Noclip( ) : Feature{ "noclip", "fly through walls" } {
		practice_only( );
		needs< Practice >( );
	}

	Timescale::Timescale( ) : Feature{ "timescale", "slow the game down or speed it up" } {
		practice_only( );
		needs< Practice >( );
	}

	// -- savestates --

	Savestates::Savestates( ) : Feature{ "savestates", "save and load the player's position and state" } {
		practice_only( );
		needs< Practice >( );
	}

	void Savestates::install( ) {
		// the tests' clients run in a process that never loads the game.
		if( &client( ) != &g_client ) {
			if( m_asked ) {
				m_start_problem = "they need the game";
				fail( m_start_problem );
			}

			return;
		}

		char       error[ 160 ];
		const bool installed = m_asked && savestates::install_early( error, sizeof( error ) );

		// anything it hooked stays for the session, even after a failure.
		m_in_this_game = m_asked && savestates::early_state( ).m_attempted;

		// the next start through the boot step asks after a game with them, and only then.
		if( !game_restart::mark_instant( client( ).user_data( ), m_in_this_game ) )
			early_log( "[p2sr] instant savestates: the next start can't know this one's: the user data folder couldn't "
			           "be written" );

		// asked for, but they didn't go in.
		if( m_asked && !installed ) {
			m_start_problem = std::string{ "instant savestates couldn't start: " } + error;
			fail( m_start_problem );
		}
	}

	// one line that shows which of instant savestates' hooks this start has: none of them in a default start, and
	// tier0's allocator table as the game uses it, read now.
	std::string Savestates::status( ) const {
		const savestates::early_state_t state = savestates::early_state( );

		// the allocator table.
		char table[ 128 ];

		if( state.m_table_read )
			std::snprintf( table, sizeof( table ), "tier0's allocator table: %u of %u slots %s",
			               static_cast< unsigned >( state.m_foreign ? state.m_foreign : state.m_checked ),
			               static_cast< unsigned >( state.m_checked ),
			               state.m_foreign ? "point outside tier0 (patched)" : "are tier0's own (unpatched)" );
		else
			std::snprintf( table, sizeof( table ), "tier0's allocator %s",
			               state.m_allocator ? "goes to the arena" : "isn't hooked" );

		// the hooks, or why there are none.
		char line[ 400 ];

		if( state.m_attempted )
			std::snprintf(
			    line, sizeof( line ),
			    "instant savestates: on this start, never legal: the system's memory and file calls, "
			    "the thread waits and the module guards are hooked; %s; the next start asks",
			    table );
		else
			std::snprintf( line, sizeof( line ),
			               "instant savestates: off this start (%s): none of their hooks is installed; %s",
			               m_start_problem.empty( ) ? "not chosen" : m_start_problem.c_str( ), table );

		return line;
	}

	// they exist only in a start with their hooks.
	const char* Savestates::waits_for( ) const {
		if( m_in_this_game )
			return nullptr;

		if( get< game_restart::GameRestart >( ).can_restart( ) )
			return "Needs Restart with instant savestates, at the top right";

		return "Needs instant savestates, which only Practice mode's restart brings";
	}

	const char* Savestates::instant_problem( ) const {
		// was the game started without them?
		if( !m_in_this_game && get< game_restart::GameRestart >( ).can_restart( ) )
			return "savestates need instant savestates: use Restart with instant savestates in Practice mode";

		if( !m_in_this_game )
			return "savestates need instant savestates, which only Practice mode's restart brings, and this game can't "
			       "restart itself";

		// did it fail at the start?
		if( !m_start_problem.empty( ) )
			return m_start_problem.c_str( );

		// can the engine do it?
		return game( ).instant_savestates( ) ? nullptr : game( ).instant_savestates_problem( );
	}

	void Savestates::savestate_ran( bool loaded ) const {
		// the multicore fix may go on.
		get< Multicore >( ).hold( false );

		if( !loaded )
			return;

		// what the fixes keep of the frames before a load isn't the game's any more.
		get< ProjectedShadowCache >( ).invalidate_all( );
		get< ShadowDepthReuse >( ).invalidate( );
		get< PartnerView >( ).invalidate( );
		client( ).settings( ).put_options_back( );
		get< SplitscreenFullscreen >( ).lay_out( );
	}
}
