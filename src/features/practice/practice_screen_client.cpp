#include "practice_screen.h"

#include "boards/boards.h"
#include "challenge_mode/cm_finish_screen.h"
#include "client.h"
#include "client/coop_part.h"
#include "client/menus_part.h"
#include "client/part_callbacks.h"
#include "client/run_part.h"
#include "client/tools_part.h"
#include "console.h"
#include "takeover/takeover.h"
#include "text.h"

#include <string_view>

// what the Practice screen asks of the client: a map's start, its recorded partner and takeover, and its commands.
namespace p2sr::practice {
	namespace {
		// p2sr_practice_start <map> [cm|nocm]: the screen's Start.
		void start_command( const sdk::CCommand& command ) {
			auto&                  screen = g_client.get< PracticeScreen >( );
			const char*            map    = command.Arg( 1 );
			const std::string_view choice = command.Arg( 2 );

			// cm or nocm sets the screen's Challenge mode switch first.
			if( choice == "cm" || choice == "nocm" )
				screen.set_challenge( choice == "cm" );

			const bool started = screen.start_map( map );

			console_print( started ? "[p2sr] practice screen: starting %s\n"
			                       : "[p2sr] practice screen: %s couldn't start\n",
			               map );
		}

		// p2sr_practice_partner <map>: its Start with a recorded partner.
		void partner_command( const sdk::CCommand& command ) {
			const char* map     = command.Arg( 1 );
			const bool  started = g_client.get< PracticeScreen >( ).start_map( map, true );

			console_print( started ? "[p2sr] practice screen: starting %s with a recorded partner\n"
			                       : "[p2sr] practice screen: %s couldn't start with a recorded partner\n",
			               map );
		}
	}

	void PracticeScreen::install( ) {
		install( { &config( ), client_actions( ) } );
	}

	void PracticeScreen::first_frame( ) {
		game( ).add_command( "p2sr_practice_start",
		                     "Start a map in practice through the Practice screen: p2sr_practice_start <map> [cm|nocm].",
		                     &start_command );

		game( ).add_command( "p2sr_practice_partner",
		                     "Start a coop map in practice with a recorded partner through the Practice screen: "
		                     "p2sr_practice_partner <map>.",
		                     &partner_command );
	}

	practice_actions_t PracticeScreen::client_actions( ) const {
		practice_actions_t actions{ };
		actions.m_context = &client( );

		// start a map.
		actions.m_start         = component_callback< &PracticeScreen::start_practice >;
		actions.m_edit_triggers = component_callback< &PracticeScreen::start_with_triggers >;
		actions.m_start_partner = component_callback< &PracticeScreen::practise_with_partner >;

		// the recorded partner's card.
		actions.m_partner_offered  = component_callback< &PracticeScreen::partner_offered >;
		actions.m_partner_run      = component_callback< &PracticeScreen::read_partner_run >;
		actions.m_partner_revision = component_callback< &PracticeScreen::partner_revision >;
		actions.m_player_robot     = coop_callback< &CoopPart::m_recorded_partner, &recorded_partner::RecordedPartner::player_robot >;
		actions.m_set_player_robot = coop_callback< &CoopPart::m_recorded_partner, &recorded_partner::RecordedPartner::set_player_robot >;
		actions.m_retry_partner    = component_callback< &boards::Boards::retry_partner_demo >;

		actions.m_takeover = takeover_actions( );

		// over the pause menu.
		actions.m_paused = menus_callback< &MenusPart::over_pause >;

		return actions;
	}

	takeover_actions_t PracticeScreen::takeover_actions( ) const {
		takeover_actions_t actions{ };

		actions.m_offered = component_callback< &PracticeScreen::takeover_offered >;
		actions.m_run     = component_callback< &PracticeScreen::read_takeover_run >;
		actions.m_retry   = component_callback< &boards::Boards::retry_partner_demo >;

		// the takeover's own part.
		actions.m_revision  = component_callback< &takeover::Takeover::revision >;
		actions.m_start     = component_callback< &takeover::Takeover::start_ahead >;
		actions.m_look_away = component_callback< &takeover::Takeover::look_away >;

		return actions;
	}

	// -- the starts --

	bool PracticeScreen::start_practice( const char* map, bool challenge ) {
		// its sessions come back to the Practice screen.
		get< cm::CmFinishScreen >( ).set_chamber_list( cm::chamber_list_t::practice );

		// practice, without the recorded partner or takeover of an earlier start.
		client( ).set_mode( run_mode_t::practice );
		client( ).coop( ).m_recorded_partner.stop( );
		get< takeover::Takeover >( ).stop( );

		// a coop map outside a coop session starts as Solo Co-op.
		if( cm::practice_solo_coop( map, client( ).game_state( ).m_coop_role ) )
			return client( ).coop( ).start_solo_coop( map, challenge );

		// a paused game has to run again before it can change the map.
		if( client( ).game_state( ).m_map[ 0 ] && !client( ).menus( ).resume_game( ) )
			return false;

		return client( ).run( ).start_map( map, challenge );
	}

	// Edit triggers starts the map the same way, and its trigger editor opens there.
	bool PracticeScreen::start_with_triggers( const char* map, bool challenge ) {
		ToolsPart& tools = client( ).tools( );

		// remember the map before it starts.
		copy_text( tools.m_edit_triggers_map, map );

		if( start_practice( map, challenge ) )
			return true;

		// it didn't start, so no editor waits for it.
		tools.m_edit_triggers_map[ 0 ] = '\0';
		return false;
	}

	// a session that follows its chamber changes.
	bool PracticeScreen::practise_with_partner( const char* map ) {
		get< cm::CmFinishScreen >( ).set_chamber_list( cm::chamber_list_t::practice );
		get< takeover::Takeover >( ).stop( );

		return client( ).coop( ).start_partner( map );
	}

	// -- the cards --

	// the run the partner would play: the WR.
	void PracticeScreen::read_partner_run( const char* map, partner_run_t& run ) {
		run.m_demo = client( ).coop( ).m_recorded_partner.demo( map, run.m_player );

		// its time and players, once the boards know them.
		timer::board_run_t board{ };
		get< boards::Boards >( ).board_run( map, timer::comparison_t::world_record, board );

		run.m_ticks = board.m_ticks;
		copy_text( run.m_runners, board.m_label );
	}

	// in run mode too: starting it switches to practice.
	bool PracticeScreen::partner_offered( ) const {
		// a partner who is here plays the other robot.
		if( client( ).menus( ).online_coop( ) )
			return false;

		return client( ).coop( ).m_recorded_partner.installed( ) &&
		       client( ).feature_available( feature_t::recorded_partner ) &&
		       client( ).feature( feature_t::recorded_partner ) != 0;
	}

	std::uint32_t PracticeScreen::partner_revision( ) const {
		return get< boards::Boards >( ).revision( ) + get< boards::Boards >( ).runs_revision( );
	}

	// in run mode too: starting it switches to practice.
	bool PracticeScreen::takeover_offered( ) const {
		const takeover::Takeover& takeover = get< takeover::Takeover >( );

		return takeover.works( ) && takeover.value( ) != 0;
	}

	void PracticeScreen::read_takeover_run( const char* map, bool partner, takeover_run_t& run ) {
		takeover::Takeover& takeover = get< takeover::Takeover >( );

		// a recorded partner plays the other robot, else both are the player's.
		takeover::robots_t robots{ };

		if( cm::coop_map( map ) ) {
			robots.m_slot = client( ).coop( ).m_recorded_partner.player_robot( ) == robot_t::orange ? 1 : 0;
			robots.m_both = !partner;
		}

		// its points are read from now on.
		takeover.look_ahead( map, robots );
		run.m_problem = takeover.run_problem( );
		run.m_demo    = takeover.demo_state( );

		// the WR's time and runners, once the boards know them.
		timer::board_run_t record{ };
		get< boards::Boards >( ).board_run( map, timer::comparison_t::world_record, record );

		run.m_ticks = record.m_ticks;
		copy_text( run.m_runners, record.m_label );
	}
}
