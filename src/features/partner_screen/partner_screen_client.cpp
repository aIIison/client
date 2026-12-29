#include "client.h"
#include "client/part_callbacks.h"
#include "partner_screen.h"
#include "partner_session/partner_session.h"
#include "partner_sets/partner_sets.h"
#include "recorded_partner/recorded_partner.h"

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
		actions.m_start     = component_callback< &partner_session::PartnerSession::start >;
		actions.m_robot     = component_callback< &recorded_partner::RecordedPartner::player_robot >;
		actions.m_set_robot = component_callback< &recorded_partner::RecordedPartner::set_player_robot >;

		install( actions );
	}
}
