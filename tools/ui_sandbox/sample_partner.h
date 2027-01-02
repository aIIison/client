#pragma once

#include "events.h"
#include "partner_screen/partner_screen.h"
#include "partner_sets/partner_sets.h"
#include "ui.h"

#include <string>

// ui_sandbox --partner: the screen of a full coop run with a recorded partner, with the shipped list of runs and
// demos in a made-up state. Download and Cancel change the state, and nothing is downloaded.
namespace p2sr::sandbox {
	class SamplePartner {
	public:
		explicit SamplePartner( Ui& ui );
		SamplePartner( const SamplePartner& )            = delete;
		SamplePartner& operator=( const SamplePartner& ) = delete;

		// stage: needed, downloading, ready, or missing, where one run couldn't be downloaded.
		bool start( const std::string& stage );

	private:
		// the screen's actions.
		partner_sets::state_t state( ) const;
		partner_sets::level_t level( const char* map, std::int32_t visit ) const;
		bool                  download( );
		void                  cancel( );
		const char*           blocked( const partner_session::start_point_t& from ) const;
		const char*           start_run( robot_t robot, const partner_session::start_point_t& from );
		robot_t               robot( ) const;
		void                  set_robot( robot_t robot );

		Ui&                           m_ui;
		Events                        m_events;
		partner_sets::list_t          m_list;
		partner_screen::PartnerScreen m_screen;
		std::string                   m_stage;
		robot_t                       m_robot{ robot_t::blue };
	};
}
