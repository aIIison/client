#pragma once

#include "config.h"
#include "events.h"
#include "practice/practice_screen.h"
#include "ui.h"

#include <string>

// ui_sandbox --practice: the Practice screen, opened at a remembered map in chapter 3. Start says what the game
// would do.
namespace p2sr::sandbox {
	class SamplePractice {
	public:
		explicit SamplePractice( Ui& ui );
		SamplePractice( const SamplePractice& )            = delete;
		SamplePractice& operator=( const SamplePractice& ) = delete;

		// badge: the --badge state the tag shows; partner: the partner's demo state, with " orange" when the player
		// plays orange, empty for none; takeover: the demo state of a run taken over, empty to start from the
		// beginning.
		bool start( const std::string& badge, const std::string& partner, const std::string& takeover );

	private:
		bool                         install_screen( bool partner );
		practice::takeover_actions_t takeover_actions( );

		// the screen's actions: each says what the game would do.
		bool say( const char* format, const char* map );
		bool edit_triggers( const char* map, bool challenge );
		bool start_map( const char* map, bool challenge );
		bool start_partner( const char* map );
		void partner_run( const char* map, practice::partner_run_t& run );
		void set_player_robot( robot_t robot );
		void takeover_run( const char* map, bool partner, practice::takeover_run_t& run );
		void compare( timer::comparison_t comparison );

		Ui&                            m_ui;
		Config                         m_config;
		Events                         m_events;
		practice::PracticeScreen       m_screen;
		recorded_partner::demo_state_t m_demo{ };
		robot_t                        m_player{ robot_t::blue };
		ghost::demo_state_t            m_takeover_demo{ };
		timer::comparison_t            m_comparison{ timer::comparison_t::world_record };
	};
}
