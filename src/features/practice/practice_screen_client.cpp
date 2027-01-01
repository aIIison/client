#include "practice_screen.h"

#include "boards/boards.h"
#include "challenge_mode/cm_finish_screen.h"
#include "client.h"
#include "client_callbacks.h"
#include "console.h"
#include "menus/game_menu.h"
#include "partner_session/partner_session.h"
#include "partner_sets/partner_sets.h"
#include "partner_sets/progress.h"
#include "recorded_partner/recorded_partner.h"
#include "run/map_start.h"
#include "takeover/takeover.h"
#include "text.h"
#include "triggers/trigger_tools.h"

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
		actions.m_player_robot     = component_callback< &recorded_partner::RecordedPartner::player_robot >;
		actions.m_set_player_robot = component_callback< &recorded_partner::RecordedPartner::set_player_robot >;
		actions.m_download_partner = component_callback< &PracticeScreen::download_demos >;

		actions.m_takeover = takeover_actions( );

		// over the pause menu.
		actions.m_paused = component_callback< &menu::GameMenu::over_pause >;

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
		actions.m_pick      = component_callback< &takeover::Takeover::set_point >;

		return actions;
	}

	// -- the starts --

	bool PracticeScreen::start_practice( const char* map, bool challenge ) {
		// its sessions come back to the Practice screen.
		get< cm::CmFinishScreen >( ).set_chamber_list( cm::chamber_list_t::practice );

		// practice, without the recorded partner or takeover of an earlier start.
		client( ).set_mode( run_mode_t::practice );
		get< recorded_partner::RecordedPartner >( ).stop( );
		get< takeover::Takeover >( ).stop( );

		// a coop map outside a coop session starts as Solo Co-op.
		if( cm::practice_solo_coop( map, client( ).game_state( ).m_coop_role ) )
			return get< map_start::MapStart >( ).start_solo_coop( map, challenge );

		// a paused game has to run again before it can change the map.
		if( client( ).game_state( ).m_map[ 0 ] && !get< menu::GameMenu >( ).resume_game( ) )
			return false;

		return get< map_start::MapStart >( ).start_map( map, challenge );
	}

	// Edit triggers starts the map the same way, and its trigger editor opens there.
	bool PracticeScreen::start_with_triggers( const char* map, bool challenge ) {
		triggers::TriggerTools& tools = get< triggers::TriggerTools >( );

		// it waits for the map before that starts.
		tools.open_in_next_level( map );

		if( start_practice( map, challenge ) )
			return true;

		// it didn't start, so no editor waits for it.
		tools.open_in_next_level( "" );
		return false;
	}

	// a session that follows its chamber changes. out of challenge mode it is a full run from there.
	const char* PracticeScreen::practise_with_partner( const char* map, bool challenge ) {
		get< cm::CmFinishScreen >( ).set_chamber_list( cm::chamber_list_t::practice );
		get< takeover::Takeover >( ).stop( );

		recorded_partner::RecordedPartner& partner = get< recorded_partner::RecordedPartner >( );

		if( challenge )
			return partner.start( map ) ? nullptr : "The chamber couldn't start with a recorded partner";

		partner_session::start_point_t from{ };
		from.m_map = map;

		return get< partner_session::PartnerSession >( ).start( partner.player_robot( ), from );
	}

	// -- the cards --

	// the run the partner would play: the WR, or the full run's level.
	void PracticeScreen::read_partner_run( const char* map, bool challenge, partner_run_t& run ) {
		if( !challenge ) {
			read_full_run( map, run );
			return;
		}

		run.m_demo = get< recorded_partner::RecordedPartner >( ).demo( map, run.m_player );

		// its time and players, once the boards know them.
		timer::board_run_t board{ };
		get< boards::Boards >( ).board_run( map, timer::comparison_t::world_record, board );

		run.m_ticks = board.m_ticks;
		copy_text( run.m_runners, board.m_label );
	}

	void PracticeScreen::read_full_run( const char* map, partner_run_t& run ) {
		using partner_sets::phase_t;
		using recorded_partner::demo_state_t;

		// never from a hub or Art Therapy.
		const partner_session::start_point_t* const point = partner_session::find_start_point( map );
		if( !point ) {
			run.m_demo    = demo_state_t::no_demo;
			run.m_problem = "All Main Courses can't start in this chamber";
			return;
		}

		// who plays it, how fast, and how far it goes on.
		const partner_sets::PartnerSets& sets  = get< partner_sets::PartnerSets >( );
		const partner_sets::state_t      state = sets.state( );
		const partner_sets::level_t      level = sets.level( map );

		run.m_ticks = level.m_segment ? level.m_segment->m_ticks : no_time;
		copy_text( run.m_runners, partner_sets::runners_text( level ) );
		copy_text( run.m_goes_on, partner_session::goes_on_text( *point ) );

		// are the demos of every level it goes through here?
		run.m_problem = get< partner_session::PartnerSession >( ).blocked( *point );
		if( !run.m_problem ) {
			run.m_demo = demo_state_t::ready;
			return;
		}

		const bool idle = state.m_phase == phase_t::idle || state.m_phase == phase_t::cancelled;

		if( idle && level.failed( ) ) {
			run.m_demo = demo_state_t::failed;
			return;
		}

		run.m_demo        = state.m_phase == phase_t::downloading ? demo_state_t::downloading : demo_state_t::unknown;
		run.m_to_download = idle;
		copy_text( run.m_demos, partner_sets::progress_text( state ) );
	}

	// the WR's after it failed, or the full run's that are missing.
	void PracticeScreen::download_demos( bool challenge ) {
		if( challenge )
			get< boards::Boards >( ).retry_partner_demo( );
		else
			get< partner_sets::PartnerSets >( ).download( );
	}

	// in run mode too: starting it switches to practice.
	bool PracticeScreen::partner_offered( ) const {
		// a partner who is here plays the other robot.
		if( client( ).game_state( ).online_coop( ) )
			return false;

		return get< recorded_partner::RecordedPartner >( ).switched_on( );
	}

	std::uint32_t PracticeScreen::partner_revision( ) const {
		const boards::Boards&       boards = get< boards::Boards >( );
		const partner_sets::state_t demos  = get< partner_sets::PartnerSets >( ).state( );

		return boards.revision( ) + boards.runs_revision( ) + partner_sets::revision_of( demos );
	}

	// in run mode too: starting it switches to practice.
	bool PracticeScreen::takeover_offered( ) const {
		// a partner who is here can't be put where the run was.
		if( client( ).game_state( ).online_coop( ) )
			return false;

		const takeover::Takeover& takeover = get< takeover::Takeover >( );

		return takeover.works( ) && takeover.value( ) != 0;
	}

	void PracticeScreen::read_takeover_run( const char* map, robot_t player, bool partner, takeover_run_t& run ) {
		takeover::Takeover& takeover = get< takeover::Takeover >( );

		// a recorded partner plays the other robot, else both are the player's.
		takeover::robots_t robots{ };

		if( cm::coop_map( map ) ) {
			robots.m_slot = player == robot_t::orange ? 1 : 0;
			robots.m_both = !partner;
		}

		// it is read from now on.
		takeover.look_ahead( map, robots );
		run.m_problem  = takeover.run_problem( );
		run.m_demo     = takeover.demo_state( );
		run.m_timeline = &takeover.timeline( );
		run.m_point    = takeover.point( );

		// the WR's time and runners, once the boards know them.
		timer::board_run_t record{ };
		get< boards::Boards >( ).board_run( map, timer::comparison_t::world_record, record );

		run.m_ticks = record.m_ticks;
		copy_text( run.m_runners, record.m_label );
	}
}
