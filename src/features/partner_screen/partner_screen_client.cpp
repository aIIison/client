#include "client.h"
#include "client_callbacks.h"
#include "partner_screen.h"
#include "partner_session/partner_session.h"
#include "partner_sets/partner_sets.h"
#include "recorded_partner/recorded_partner.h"
#include "run/run_mode.h"

// what the recorded partner's screen asks of the client: the run's demos, and the run.
namespace p2sr::partner_screen {
	void PartnerScreen::install( ) {
		// without the partner there is nothing to show.
		if( !get< recorded_partner::RecordedPartner >( ).installed( ) )
			return;

		actions_t actions{ };
		actions.m_context = &client( );

		// the run's demos.
		actions.m_state    = component_callback< &partner_sets::PartnerSets::state >;
		actions.m_level    = component_callback< &partner_sets::PartnerSets::level >;
		actions.m_download = component_callback< &partner_sets::PartnerSets::download >;
		actions.m_cancel   = component_callback< &partner_sets::PartnerSets::cancel >;

		// the run, and who plays which robot.
		actions.m_blocked   = component_callback< &partner_session::PartnerSession::blocked >;
		actions.m_start     = component_callback< &PartnerScreen::start_run >;
		actions.m_robot     = component_callback< &recorded_partner::RecordedPartner::player_robot >;
		actions.m_set_robot = component_callback< &recorded_partner::RecordedPartner::set_player_robot >;

		install( actions );
	}

	// in practice until the player is back at the main menu.
	const char* PartnerScreen::start_run( robot_t robot, const partner_session::start_point_t& from ) {
		run_mode::RunMode& run_mode = get< run_mode::RunMode >( );
		run_mode.practise_until_menu( );

		const char* const why = get< partner_session::PartnerSession >( ).start( robot, from );
		if( why )
			run_mode.end_visit( );

		return why;
	}
}
