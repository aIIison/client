#include "menus_part.h"

#include "coop_part.h"
#include "demos_part.h"
#include "feature_table.h"
#include "fullgame/fullgame.h"
#include "game_part.h"
#include "mod_loader.h"
#include "os.h"
#include "part_callbacks.h"
#include "run_part.h"
#include "shell.h"
#include "takeover/takeover.h"
#include "text.h"
#include "tools_part.h"
#include "version.h"

#include <cstdint>
#include <string>

// the Fullgame and Practice screens: how their buttons start a run or a map.
namespace p2sr {

	namespace {
		template < auto function >
		constexpr auto partner_callback = member_callback< &Client::coop, &CoopPart::m_recorded_partner, function >;

		template < auto function >
		constexpr auto sets_callback = member_callback< &Client::coop, &CoopPart::m_partner_sets, function >;

		template < auto function >
		constexpr auto session_callback = member_callback< &Client::coop, &CoopPart::m_partner_session, function >;
	}

	// -- the Fullgame screen --

	void MenusPart::install_fullgame( ) {
		// the game's own saves, which Continue loads the newest of; only read.
		RunPart& run       = m_client->run( );
		run.m_saves_folder = folder_of( os::executable_path( ) ) + "/portal2/SAVE";

		// the run saves bundled with the client; the screen keeps its own copy.
		const std::string run_saves = Client::run_saves_folder( );

		fullgame::FullgameScreen::sources_t sources{ };

		// what the screen works with.
		sources.m_ui        = &m_client->ui( );
		sources.m_store     = &m_client->store( );
		sources.m_config    = &m_client->config( );
		sources.m_events    = &m_client->events( );
		sources.m_timer     = &m_client->get< fullgame::Timer >( );
		sources.m_saves     = run.m_saves_folder.c_str( );
		sources.m_run_saves = run_saves.c_str( );
		sources.m_actions   = fullgame_actions( );

		// the Board tab: speedrun.com's boards, cached in the user data folder.
		sources.m_user_data  = m_client->user_data( ).c_str( );
		sources.m_user_agent = user_agent( );
		sources.m_game_root  = &Client::game_root;

		const bool installed = m_fullgame_menu.install( sources );

		m_client->require( installed, "the Full game screen couldn't start: the UI refused its document or data" );
	}

	fullgame::fullgame_actions_t MenusPart::fullgame_actions( ) const {
		fullgame::fullgame_actions_t actions{ };
		actions.m_context = m_client;

		// start a run.
		actions.m_run_mode    = menus_callback< &MenusPart::play_in_run_mode >;
		actions.m_start       = menus_callback< &MenusPart::play_fullgame >;
		actions.m_load        = menus_callback< &MenusPart::play_run_save >;
		actions.m_coop_lobby  = menus_callback< &MenusPart::play_coop_fullgame >;
		actions.m_splitscreen = menus_callback< &MenusPart::play_solo_coop >;
		actions.m_continue    = menus_callback< &MenusPart::continue_fullgame >;

		// watch a run from the board: its demos one after another, or its video.
		actions.m_play_demo = member_callback< &Client::demos, &DemosPart::play_demo >;
		actions.m_demo_ends = member_callback< &Client::game, &GamePart::m_engine, &EngineBridge::demo_ends >;
		actions.m_demo_tick =
		    member_callback< &Client::demos, &DemosPart::m_demo_start_engine, &demos::EngineStartFix::playback_tick >;

		// without the partner there is nobody to practise with.
		if( m_client->coop( ).m_recorded_partner.installed( ) )
			actions.m_practise_partner = menus_callback< &MenusPart::m_partner_screen,
			                                             &partner_screen::PartnerScreen::open >;

		return actions;
	}

	// a category starts at its first map, out of challenge mode, so the fullgame timer starts with it.
	bool MenusPart::play_fullgame( const char* map, bool practice ) {
		if( practice )
			m_client->set_mode( run_mode_t::practice );

		return start_checked( menus_callback< &MenusPart::start_run >, map );
	}

	bool MenusPart::start_run( const char* map, const char* ) {
		return end_run_after( m_client->run( ).start_map( map, false ) );
	}

	// as a reset, as the Restart key ends it. the new run may start on the map the old one is on, which is no map change
	// for the timer, so it would carry on.
	bool MenusPart::end_run_after( bool started ) {
		if( started )
			m_client->get< fullgame::Timer >( ).reset_run( );

		return started;
	}

	// the full game or its first chapter from one of the client's run saves.
	bool MenusPart::play_run_save( const char* save, bool practice ) {
		if( practice )
			m_client->set_mode( run_mode_t::practice );

		return start_checked( menus_callback< &MenusPart::start_run_save >, save );
	}

	bool MenusPart::start_run_save( const char* save, const char* ) {
		return end_run_after( load_save( save, nullptr ) );
	}

	bool MenusPart::load_save( const char* save, const char* ) {
		char command[ 96 ];

		return fullgame::load_line( save, command, sizeof( command ) ) && m_client->run_command( command );
	}

	// the game's newest save, which goes on with a run that is going.
	bool MenusPart::continue_fullgame( const char* save ) {
		preflight::start_t start{ };

		start.m_run         = menus_callback< &MenusPart::load_save >;
		start.m_context     = m_client;
		start.m_target      = save;
		start.m_run_goes_on = m_client->get< fullgame::Timer >( ).state( ) == timer::timer_state_t::running;

		return m_preflight.start( start );
	}

	bool MenusPart::play_coop_fullgame( const char* map, const char* category, bool practice ) {
		if( !practice )
			return start_checked( menus_callback< &MenusPart::start_coop_run >, map, category );

		// practice skips the check, and switches the mode once the start worked.
		if( !start_coop_run( map, category ) )
			return false;

		m_client->set_mode( run_mode_t::practice );
		return true;
	}

	bool MenusPart::start_coop_run( const char* map, const char* category ) {
		CoopPart& coop = m_client->coop( );

		// without a partner, the coop lobby hosts the campaign on this map. its Start ends a run that is going.
		if( !m_client->run( ).partner_ready( ) )
			return m_client->feature_active( feature_t::coop_lobby ) && coop.m_coop_lobby.open( map, category );

		// an online session becomes a campaign first: a challenge mode one would load the map in that mode.
		if( coop.m_match_lobby.state( ).m_role == lobby_role_t::host )
			coop.m_match_lobby.host( map, lobby_mode_t::campaign );

		return end_run_after( m_client->run( ).start_map( map, false ) );
	}

	// Solo Co-op: a splitscreen game of its own on the category's map.
	bool MenusPart::play_solo_coop( const char* map, bool practice ) {
		if( !cm::coop_map( map ) )
			return false;

		if( practice )
			m_client->set_mode( run_mode_t::practice );

		return start_checked( menus_callback< &MenusPart::start_solo_coop_run >, map );
	}

	bool MenusPart::start_solo_coop_run( const char* map, const char* ) {
		return end_run_after( m_client->coop( ).start_solo_coop( map ) );
	}

	// -- the partner screen --

	void MenusPart::install_partner_screen( ) {
		if( !m_client->coop( ).m_recorded_partner.installed( ) )
			return;

		partner_screen::PartnerScreen::sources_t sources{ };
		sources.m_ui     = &m_client->ui( );
		sources.m_events = &m_client->events( );

		partner_screen::actions_t& actions = sources.m_actions;
		actions.m_context                  = m_client;

		// the run's demos.
		actions.m_state    = sets_callback< &partner_sets::PartnerSets::state >;
		actions.m_level    = sets_callback< &partner_sets::PartnerSets::level >;
		actions.m_download = sets_callback< &partner_sets::PartnerSets::download >;
		actions.m_cancel   = sets_callback< &partner_sets::PartnerSets::cancel >;

		// the run, and who plays which robot.
		actions.m_blocked   = session_callback< &partner_session::PartnerSession::blocked >;
		actions.m_start     = session_callback< &partner_session::PartnerSession::start >;
		actions.m_robot     = partner_callback< &recorded_partner::RecordedPartner::player_robot >;
		actions.m_set_robot = partner_callback< &recorded_partner::RecordedPartner::set_player_robot >;

		m_client->require( m_partner_screen.install( sources ),
		                   "the recorded partner's screen couldn't start: the UI refused its document or data" );
	}

	// -- the Practice screen --

	void MenusPart::install_practice( ) {
		practice::PracticeScreen::sources_t sources{ };

		// what the screen works with.
		sources.m_ui      = &m_client->ui( );
		sources.m_config  = &m_client->config( );
		sources.m_events  = &m_client->events( );
		sources.m_actions = practice_actions( );

		const bool installed = m_practice.install( sources );

		m_client->require( installed, "the Practice screen couldn't start: the UI refused its document or data" );
	}

	practice::practice_actions_t MenusPart::practice_actions( ) const {
		practice::practice_actions_t actions{ };
		actions.m_context = m_client;

		// start a map.
		actions.m_start         = menus_callback< &MenusPart::start_practice >;
		actions.m_edit_triggers = menus_callback< &MenusPart::practice_triggers >;
		actions.m_start_partner = menus_callback< &MenusPart::practice_with_recorded_partner >;

		// the recorded partner's card.
		actions.m_partner_offered  = menus_callback< &MenusPart::partner_offered >;
		actions.m_partner_run      = menus_callback< &MenusPart::partner_run >;
		actions.m_partner_revision = menus_callback< &MenusPart::partner_revision >;
		actions.m_player_robot     = partner_callback< &recorded_partner::RecordedPartner::player_robot >;
		actions.m_set_player_robot = partner_callback< &recorded_partner::RecordedPartner::set_player_robot >;
		actions.m_retry_partner    = boards_callback< &boards::Boards::retry_partner_demo >;

		actions.m_takeover = practice_takeover_actions( );

		// over the pause menu.
		actions.m_paused = menus_callback< &MenusPart::over_pause >;

		return actions;
	}

	practice::takeover_actions_t MenusPart::practice_takeover_actions( ) const {
		practice::takeover_actions_t actions{ };

		actions.m_offered = menus_callback< &MenusPart::takeover_offered >;
		actions.m_run     = menus_callback< &MenusPart::takeover_run >;
		actions.m_retry   = boards_callback< &boards::Boards::retry_partner_demo >;

		// the takeover's own part.
		actions.m_revision  = component_callback< &takeover::Takeover::revision >;
		actions.m_start     = component_callback< &takeover::Takeover::start_ahead >;
		actions.m_look_away = component_callback< &takeover::Takeover::look_away >;

		return actions;
	}

	bool MenusPart::start_practice( const char* map, bool challenge ) {
		// its sessions come back to the Practice screen.
		m_cm_finish.set_chamber_list( cm::chamber_list_t::practice );

		// practice, without the recorded partner or takeover of an earlier start.
		m_client->set_mode( run_mode_t::practice );
		m_client->coop( ).m_recorded_partner.stop( );
		m_client->get< takeover::Takeover >( ).stop( );

		// a coop map outside a coop session starts as Solo Co-op.
		if( cm::practice_solo_coop( map, m_client->game_state( ).m_coop_role ) )
			return m_client->coop( ).start_solo_coop( map, challenge );

		// a paused game has to run again before it can change the map.
		if( m_client->game_state( ).m_map[ 0 ] && !resume_game( ) )
			return false;

		return m_client->run( ).start_map( map, challenge );
	}

	// Edit triggers starts the map the same way, and its trigger editor opens there.
	bool MenusPart::practice_triggers( const char* map, bool challenge ) {
		ToolsPart& tools = m_client->tools( );

		// remember the map before it starts.
		copy_text( tools.m_edit_triggers_map, map );

		if( start_practice( map, challenge ) )
			return true;

		// it didn't start, so no editor waits for it.
		tools.m_edit_triggers_map[ 0 ] = '\0';
		return false;
	}

	// a session that follows its chamber changes.
	bool MenusPart::practice_with_recorded_partner( const char* map ) {
		m_cm_finish.set_chamber_list( cm::chamber_list_t::practice );
		m_client->get< takeover::Takeover >( ).stop( );

		return m_client->coop( ).start_partner( map );
	}

	// the run the partner would play: the WR.
	void MenusPart::partner_run( const char* map, practice::partner_run_t& run ) {
		run.m_demo = m_client->coop( ).m_recorded_partner.demo( map, run.m_player );

		// its time and players, once the boards know them.
		timer::board_run_t board{ };
		m_boards.board_run( map, timer::comparison_t::world_record, board );

		run.m_ticks = board.m_ticks;
		copy_text( run.m_runners, board.m_label );
	}

	std::uint32_t MenusPart::partner_revision( ) const {
		return m_boards.revision( ) + m_boards.runs_revision( );
	}

	// in run mode too: starting it switches to practice.
	bool MenusPart::takeover_offered( ) const {
		const takeover::Takeover& takeover = m_client->get< takeover::Takeover >( );

		return takeover.works( ) && takeover.value( ) != 0;
	}

	void MenusPart::takeover_run( const char* map, bool partner, practice::takeover_run_t& run ) {
		takeover::Takeover& takeover = m_client->get< takeover::Takeover >( );

		// a recorded partner plays the other robot, else both are the player's.
		takeover::robots_t robots{ };

		if( cm::coop_map( map ) ) {
			robots.m_slot = m_client->coop( ).m_recorded_partner.player_robot( ) == robot_t::orange ? 1 : 0;
			robots.m_both = !partner;
		}

		// its points are read from now on.
		takeover.look_ahead( map, robots );
		run.m_problem = takeover.run_problem( );
		run.m_demo    = takeover.demo_state( );

		// the WR's time and runners, once the boards know them.
		timer::board_run_t record{ };
		m_boards.board_run( map, timer::comparison_t::world_record, record );

		run.m_ticks = record.m_ticks;
		copy_text( run.m_runners, record.m_label );
	}
}
