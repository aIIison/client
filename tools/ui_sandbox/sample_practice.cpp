#include "sample_practice.h"

#include "sandbox_common.h"
#include "text.h"

#include <cstdio>
#include <cstring>

namespace p2sr::sandbox {
	SamplePractice::SamplePractice( Ui& ui ) : m_ui( ui ) {
	}

	bool SamplePractice::start( const std::string& badge, const std::string& partner ) {
		// the screen opens where the last practice map was: Fizzler Intro, or
		// Doors with a partner.
		const setting_id_t last = m_config.add( { practice::PracticeScreen::last_map_setting, "client", "Practice",
		                                          "Last practice map", "", setting_type_t::text, 0.0, 0.0, 0.0, "" } );
		m_config.set_text( last, partner.empty( ) ? "sp_a2_fizzler_intro" : "mp_coop_doors" );

		using recorded_partner::demo_state_t;
		const auto is = [ & ]( const char* state ) { return partner.compare( 0, std::strlen( state ), state ) == 0; };
		m_demo        = is( "unknown" )   ? demo_state_t::unknown
		                : is( "ready" )   ? demo_state_t::ready
		                : is( "no_demo" ) ? demo_state_t::no_demo
		                : is( "failed" )  ? demo_state_t::failed
		                                  : demo_state_t::downloading;
		m_player      = partner.find( "orange" ) != std::string::npos ? robot_t::orange : robot_t::blue;

		practice::PracticeScreen::sources_t sources{ };
		sources.m_ui                      = &m_ui;
		sources.m_config                  = &m_config;
		sources.m_events                  = &m_events;
		sources.m_actions                 = { &start_map, this };
		sources.m_actions.m_edit_triggers = []( void* context, const char* map, bool ) {
			char text[ 160 ];
			std::snprintf( text, sizeof( text ), "The game would start %s in practice and open its trigger editor",
			               map );
			static_cast< SamplePractice* >( context )->m_ui.toast( text, toast_t::success );

			return true;
		};

		if( !partner.empty( ) ) {
			sources.m_actions.m_start_partner    = &start_partner;
			sources.m_actions.m_partner_offered  = []( void* ) { return true; };
			sources.m_actions.m_partner_run      = &partner_run;
			sources.m_actions.m_set_player_robot = &set_player_robot;
			m_config.add( recorded_partner::timing_setting_info( ) );
		}

		if( !m_screen.install( sources ) )
			return false;

		// a partner needs challenge mode; --probe practice "toggle_challenge()" shows it off.
		m_screen.set_challenge( !partner.empty( ) );

		const run_mode_t        mode  = sample_mode( badge );
		const run_mode::badge_t shown = sample_badge( badge, mode );
		m_screen.set_badge( shown );

		return m_screen.open( );
	}

	bool SamplePractice::start_map( void* context, const char* map, bool ) {
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "The game would switch to practice and start %s now", map );
		static_cast< SamplePractice* >( context )->m_ui.toast( text, toast_t::success );

		return true;
	}

	bool SamplePractice::start_partner( void* context, const char* map ) {
		char text[ 160 ];
		std::snprintf( text, sizeof( text ), "The game would start %s in Solo Co-op with a recorded partner now", map );
		static_cast< SamplePractice* >( context )->m_ui.toast( text, toast_t::success );

		return true;
	}

	// Doors' WR on the public boards (2026-12), as the sandbox's Board tab has it.
	void SamplePractice::partner_run( void* context, const char*, practice::partner_run_t& run ) {
		const auto* sample = static_cast< SamplePractice* >( context );
		run.m_player       = sample->m_player;

		run.m_demo = sample->m_demo;
		if( sample->m_demo == recorded_partner::demo_state_t::unknown )
			return;

		run.m_ticks = 374;  // 6.23
		copy_text( run.m_runners, "Luke & RealCreative (WR)" );
	}

	void SamplePractice::set_player_robot( void* context, robot_t robot ) {
		static_cast< SamplePractice* >( context )->m_player = robot;
	}
}
