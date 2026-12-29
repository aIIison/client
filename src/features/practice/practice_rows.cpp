#include "practice_rows.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client/loading_part.h"
#include "client/settings_part.h"
#include "fps/multicore.h"
#include "fps/partner_view.h"
#include "fps/projected_shadow_cache.h"
#include "fps/shadow_depth_reuse.h"
#include "practice.h"
#include "visuals/splitscreen_fullscreen.h"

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
		// asked for at this start, but they didn't go in.
		const LoadingPart& loading = client( ).loading( );

		if( loading.m_instant_start && !loading.m_instant_problem.empty( ) )
			fail( loading.m_instant_problem );
	}

	const char* Savestates::waits_for( ) const {
		const LoadingPart& loading = client( ).loading( );

		if( !loading.savestates_need( ) )
			return nullptr;

		if( loading.can_restart( ) )
			return "Needs Restart with instant savestates, at the top right";

		return "Needs instant savestates, which only Practice mode's restart brings";
	}

	const char* Savestates::instant_problem( ) const {
		const LoadingPart& loading = client( ).loading( );

		// was the game started without them?
		if( const char* need = loading.savestates_need( ) )
			return need;

		// did it fail at the start?
		if( !loading.m_instant_problem.empty( ) )
			return loading.m_instant_problem.c_str( );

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
