#include "workshop_run.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "coop/workshop_partner.h"
#include "demos/demos.h"
#include "fullgame/fullgame.h"
#include "run/run_mode.h"
#include "workshop_finish.h"

namespace p2sr::workshop {
	WorkshopRun::WorkshopRun( ) : SelfAdding{ "workshop_run", stage_t::fullgame } {
		after< fullgame::Timer >( );
	}

	void WorkshopRun::install( ) {
		sources_t sources{ };
		sources.m_context = &client( );

		// what it follows, and where it records a finished map.
		sources.m_events = &events( );
		sources.m_store  = &store( );
		sources.m_state  = &client( ).game_state( );

		// how a level began, and what is in it.
		sources.m_from_save  = engine_callback< &EngineBridge::level_from_save >;
		sources.m_has_entity = engine_callback< &EngineBridge::server_has >;

		// it counts as a chamber's attempt does, and its end opens the panel.
		sources.m_not_legal = component_callback< &run_mode::RunMode::attempt_not_legal >;
		sources.m_finished  = component_callback< &WorkshopRun::tell_finished >;
		sources.m_show      = component_callback< &FinishScreen::open >;

		if( !install( sources ) )
			fail( "workshop maps aren't timed: there is no room for its listeners" );
	}

	// its demo ends with it, and a partner's client hears of it.
	void WorkshopRun::tell_finished( const result_t& result ) {
		const bool faster = result.m_previous_pb == no_time || result.m_ticks < result.m_previous_pb;
		get< demos::Demos >( ).finish_workshop( result.m_ticks, result.m_saved && faster, result.m_last_part );

		if( !result.m_coop )
			return;

		// the next map is asked about when the panel opens.
		coop::WorkshopPartner& partner = get< coop::WorkshopPartner >( );
		partner.forget( );
		partner.tell_end( { result.m_ticks, result.m_not_legal, result.m_shown, result.m_can_go_on } );
	}
}
