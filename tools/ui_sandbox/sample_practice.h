#pragma once

#include "config.h"
#include "events.h"
#include "practice_screen/practice_screen.h"
#include "ui.h"

#include <string>

// ui_sandbox --practice: the Practice screen, opened at a remembered map in
// chapter 3. Start says what the game would do. --practice partner [state]
// [orange] opens it at Doors with a recorded partner offered, its demo in
// that state (#857).
namespace p2sr::sandbox {
	class SamplePractice {
	public:
		explicit SamplePractice( Ui& ui );
		SamplePractice( const SamplePractice& )            = delete;
		SamplePractice& operator=( const SamplePractice& ) = delete;

		// badge: the --badge state the tag shows; partner: the partner's
		// demo state, with " orange" when the player plays orange; empty for
		// none.
		bool start( const std::string& badge, const std::string& partner );

	private:
		static bool start_map( void* context, const char* map, bool challenge );
		static bool start_partner( void* context, const char* map );
		static void partner_run( void* context, const char* map, practice::partner_run_t& run );
		static void set_player_robot( void* context, robot_t robot );

		Ui&                            m_ui;
		Config                         m_config;
		Events                         m_events;
		practice::PracticeScreen       m_screen;
		recorded_partner::demo_state_t m_demo{ };
		robot_t                        m_player{ robot_t::blue };
	};
}
