#include "sample_practice.h"

#include "callback.h"
#include "partner_session/partner_session.h"
#include "run/instant_restart.h"
#include "sandbox_common.h"
#include "takeover/takeover.h"
#include "text.h"

#include <iterator>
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

		// the points of a made-up run on Fizzler Intro.
		constexpr setting_choice_t points[]{
		    { "own", "Your point" },
		    { "2.10 Blue portal", "2.10 Blue portal" },
		    { "4.85 Fizzler door opens", "4.85 Fizzler door opens" },
		    { "7.31 Cube", "7.31 Cube" },
		    { "11.62 Exit door opens", "11.62 Exit door opens" },
		    { nullptr, nullptr },
		};
	}

	SamplePractice::SamplePractice( Ui& ui ) : m_ui( ui ) {
	}

	bool SamplePractice::start( const std::string& badge, const std::string& partner, const std::string& takeover ) {
		// the screen opens where the last practice map was: Fizzler Intro, or Doors with a partner.
		const setting_id_t last = m_config.add( { practice::PracticeScreen::last_map_setting, "client", "Practice",
		                                          "Last practice map", "", setting_type_t::text, 0.0, 0.0, 0.0, "" } );
		m_config.set_text( last, partner.empty( ) ? "sp_a2_fizzler_intro" : "mp_coop_doors" );

		m_demo   = demo_state( partner );
		m_player = partner.find( "orange" ) != std::string::npos ? robot_t::orange : robot_t::blue;

		// the ghost's states are the partner's.
		m_takeover_demo = static_cast< ghost::demo_state_t >( demo_state( takeover ) );

		if( !install_screen( !partner.empty( ) ) )
			return false;

		// the takeover needs challenge mode; --probe practice "toggle_challenge()" shows the full run's partner.
		m_config.set_toggle( m_config.find( practice::TakeoverCard::start_setting ), !takeover.empty( ) );
		m_screen.set_challenge( !partner.empty( ) || !takeover.empty( ) );
		m_screen.set_badge( sample_badge( badge, sample_mode( badge ) ) );

		return m_screen.open( );
	}

	bool SamplePractice::install_screen( bool partner ) {
		// the screen's presses go to the members below.
		practice::PracticeScreen::sources_t sources{ };
		sources.m_config                  = &m_config;
		sources.m_actions.m_start         = member_callback< &SamplePractice::start_map >;
		sources.m_actions.m_context       = this;
		sources.m_actions.m_edit_triggers = member_callback< &SamplePractice::edit_triggers >;
		sources.m_actions.m_takeover      = takeover_actions( );

		if( partner ) {
			// the partner's actions only for the partner states.
			sources.m_actions.m_start_partner    = member_callback< &SamplePractice::start_partner >;
			sources.m_actions.m_partner_offered  = []( void* ) { return true; };
			sources.m_actions.m_partner_run      = member_callback< &SamplePractice::partner_run >;
			sources.m_actions.m_player_robot     = member_callback< &SamplePractice::player_robot >;
			sources.m_actions.m_set_player_robot = member_callback< &SamplePractice::set_player_robot >;
			sources.m_actions.m_download_partner = []( void*, bool ) {};
			m_config.add( recorded_partner::timing_setting_info( ) );
		}

		// as instant restarts add it.
		m_config.add( { instant_restart::lead_setting, "client", "Practice", "Wait after a restart", "",
		                setting_type_t::decimal, 3.0, 0.0, 15.0, nullptr } );
		m_screen.use( { &m_events, &m_config, nullptr, &m_ui } );
		return m_screen.install( sources );
	}

	practice::takeover_actions_t SamplePractice::takeover_actions( ) {
		// its two rows, as the takeover adds them.
		m_config.add( { takeover::point_setting, "client", "Practice", "Take over at", "", setting_type_t::choice, 0.0,
		                0.0, 0.0, "4.85 Fizzler door opens", points, std::size( points ) - 1 } );
		m_config.add( { takeover::lead_in_setting, "client", "Practice", "Lead-in", "", setting_type_t::decimal, 2.0,
		                0.0, 5.0, nullptr } );

		practice::takeover_actions_t actions{ };
		actions.m_offered   = []( void* ) { return true; };
		actions.m_look_away = []( void* ) {};
		actions.m_revision  = []( void* ) { return 0u; };
		actions.m_start     = []( void* ) { return true; };
		actions.m_retry     = []( void* ) {};
		actions.m_run       = member_callback< &SamplePractice::takeover_run >;

		return actions;
	}

	bool SamplePractice::edit_triggers( const char* map, bool ) {
		return say( m_ui, "The game would start %s in practice and open its trigger editor", map );
	}

	bool SamplePractice::start_map( const char* map, bool ) {
		return say( m_ui, "The game would switch to practice and start %s now", map );
	}

	const char* SamplePractice::start_partner( const char* map, bool challenge ) {
		say( m_ui,
		     challenge ? "The game would start %s in Solo Co-op with a recorded partner now"
		               : "The game would start a full run with a recorded partner at %s now",
		     map );

		return nullptr;
	}

	// Doors' WR on the public boards (2026-12), as the sandbox's Board tab has it.
	void SamplePractice::partner_run( const char* map, bool challenge, practice::partner_run_t& run ) {
		run.m_demo = m_demo;

		if( !challenge ) {
			if( partner_session::find_start_point( map ) )
				full_run( run );
			else
				run.m_demo = recorded_partner::demo_state_t::no_demo;

			return;
		}

		if( m_demo == recorded_partner::demo_state_t::unknown )
			return;

		run.m_ticks = 374;  // 6.23
		copy_text( run.m_runners, "Luke & RealCreative (WR)" );
	}

	// Doors in the All Main Courses run. "unknown" is a player who has none of its demos yet.
	void SamplePractice::full_run( practice::partner_run_t& run ) const {
		using recorded_partner::demo_state_t;

		run.m_ticks = 1080;  // 18.00
		copy_text( run.m_runners, "Led_Astray & Rattlery" );
		copy_text( run.m_goes_on, "Goes on to the end of Team Building." );

		if( m_demo == demo_state_t::ready )
			return;

		run.m_problem     = "The run's demos aren't all downloaded yet";
		run.m_to_download = m_demo == demo_state_t::unknown;

		if( m_demo == demo_state_t::unknown )
			copy_text( run.m_demos, "5 runs to download \xC2\xB7 249.0 MB" );
		else if( m_demo == demo_state_t::downloading )
			copy_text( run.m_demos, "Run 2 of 5 \xC2\xB7 30%" );
	}

	void SamplePractice::takeover_run( const char*, bool, practice::takeover_run_t& run ) {
		run.m_demo    = m_takeover_demo;
		run.m_problem = m_takeover_demo == ghost::demo_state_t::ready ? nullptr : "The run's demo isn't there.";

		if( m_takeover_demo == ghost::demo_state_t::unknown )
			return;

		run.m_ticks = 782;  // 13.03
		copy_text( run.m_runners, "Luke (WR)" );
	}

	robot_t SamplePractice::player_robot( ) const {
		return m_player;
	}

	void SamplePractice::set_player_robot( robot_t robot ) {
		m_player = robot;
	}
}
