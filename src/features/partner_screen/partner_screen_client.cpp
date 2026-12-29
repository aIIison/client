#include "client.h"
#include "client/coop_part.h"
#include "client/part_callbacks.h"
#include "partner_screen.h"

// what the recorded partner's screen asks of the client: the run's demos, and the run.
namespace p2sr::partner_screen {
	namespace {
		template < auto function >
		constexpr auto sets_callback = member_callback< &Client::coop, &CoopPart::m_partner_sets, function >;

		template < auto function >
		constexpr auto session_callback = member_callback< &Client::coop, &CoopPart::m_partner_session, function >;
	}

	void PartnerScreen::install( ) {
		// without the partner there is nothing to show.
		if( !client( ).coop( ).m_recorded_partner.installed( ) )
			return;

		actions_t actions{ };
		actions.m_context = &client( );

		// the run's demos.
		actions.m_state    = sets_callback< &partner_sets::PartnerSets::state >;
		actions.m_level    = sets_callback< &partner_sets::PartnerSets::level >;
		actions.m_download = sets_callback< &partner_sets::PartnerSets::download >;
		actions.m_cancel   = sets_callback< &partner_sets::PartnerSets::cancel >;

		// the run, and who plays which robot.
		actions.m_blocked   = session_callback< &partner_session::PartnerSession::blocked >;
		actions.m_start     = session_callback< &partner_session::PartnerSession::start >;
		actions.m_robot     = coop_callback< &CoopPart::m_recorded_partner, &recorded_partner::RecordedPartner::player_robot >;
		actions.m_set_robot = coop_callback< &CoopPart::m_recorded_partner, &recorded_partner::RecordedPartner::set_player_robot >;

		install( actions );
	}
}
