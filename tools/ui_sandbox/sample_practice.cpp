#include "sample_practice.h"

#include "callback.h"
#include "sandbox_common.h"
#include "text.h"

#include <cstdio>
#include <utility>

namespace p2sr::sandbox {
	namespace {
		// --practice partner <state> [orange]: the state the words start with.
		recorded_partner::demo_state_t demo_state( const std::string& partner ) {
			using recorded_partner::demo_state_t;

			// the made-up states a --practice name starts with.
			const std::pair< const char*, demo_state_t > states[]{
			    { "unknown", demo_state_t::unknown },
			    { "ready", demo_state_t::ready },
			    { "no_demo", demo_state_t::no_demo },
			    { "failed", demo_state_t::failed },
			};

			// the name may carry a suffix.
			for( const auto& [ name, state ] : states ) {
				if( partner.rfind( name, 0 ) == 0 )
					return state;
			}

			return demo_state_t::downloading;
		}
	}

	SamplePractice::SamplePractice( Ui& ui ) : m_ui( ui ) {
	}

	bool SamplePractice::start( const std::string& badge, const std::string& partner ) {
		// the screen opens where the last practice map was: Fizzler Intro, or Doors with a partner.
		const setting_id_t last = m_config.add( { practice::PracticeScreen::last_map_setting, "client", "Practice",
		                                          "Last practice map", "", setting_type_t::text, 0.0, 0.0, 0.0, "" } );
		m_config.set_text( last, partner.empty( ) ? "sp_a2_fizzler_intro" : "mp_coop_doors" );

		m_demo   = demo_state( partner );
		m_player = partner.find( "orange" ) != std::string::npos ? robot_t::orange : robot_t::blue;

		if( !install_screen( !partner.empty( ) ) )
			return false;

		// a partner needs challenge mode; --probe practice "toggle_challenge()" shows it off.
		m_screen.set_challenge( !partner.empty( ) );
		m_screen.set_badge( sample_badge( badge, sample_mode( badge ) ) );

		return m_screen.open( );
	}

	bool SamplePractice::install_screen( bool partner ) {
		// the screen's presses go to the members below.
		practice::PracticeScreen::sources_t sources{ };
		sources.m_ui                      = &m_ui;
		sources.m_config                  = &m_config;
		sources.m_events                  = &m_events;
		sources.m_actions.m_start         = member_callback< &SamplePractice::start_map >;
		sources.m_actions.m_context       = this;
		sources.m_actions.m_edit_triggers = member_callback< &SamplePractice::edit_triggers >;

		if( partner ) {
			// the partner's actions only for the partner states.
			sources.m_actions.m_start_partner    = member_callback< &SamplePractice::start_partner >;
			sources.m_actions.m_partner_offered  = []( void* ) { return true; };
			sources.m_actions.m_partner_run      = member_callback< &SamplePractice::partner_run >;
			sources.m_actions.m_set_player_robot = member_callback< &SamplePractice::set_player_robot >;
			m_config.add( recorded_partner::timing_setting_info( ) );
		}

		return m_screen.install( sources );
	}

	bool SamplePractice::say( const char* format, const char* map ) {
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), format, map );
		m_ui.toast( text, toast_t::success );

		return true;
	}

	bool SamplePractice::edit_triggers( const char* map, bool ) {
		return say( "The game would start %s in practice and open its trigger editor", map );
	}

	bool SamplePractice::start_map( const char* map, bool ) {
		return say( "The game would switch to practice and start %s now", map );
	}

	bool SamplePractice::start_partner( const char* map ) {
		return say( "The game would start %s in Solo Co-op with a recorded partner now", map );
	}

	// Doors' WR on the public boards (2026-12), as the sandbox's Board tab has it.
	void SamplePractice::partner_run( const char*, practice::partner_run_t& run ) {
		run.m_player = m_player;
		run.m_demo   = m_demo;

		if( m_demo == recorded_partner::demo_state_t::unknown )
			return;

		run.m_ticks = 374;  // 6.23
		copy_text( run.m_runners, "Luke & RealCreative (WR)" );
	}

	void SamplePractice::set_player_robot( robot_t robot ) {
		m_player = robot;
	}
}
