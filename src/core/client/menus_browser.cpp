#include "menus_part.h"

#include "console.h"
#include "coop_part.h"
#include "demos_part.h"
#include "events.h"
#include "feature_table.h"
#include "game_part.h"
#include "mod_loader.h"
#include "run_part.h"
#include "ui.h"
#include "update_check/update_check.h"

#include <cstdint>
#include <string>

// the challenge mode browser and the run-finished panel: what their buttons do.
namespace p2sr {

	namespace {
		template < auto function >
		constexpr auto boards_callback = menus_callback< &MenusPart::m_boards, function >;

		template < auto function >
		constexpr auto lobby_callback = member_callback< &Client::coop, &CoopPart::m_match_lobby, function >;
	}

	// -- the browser --

	void MenusPart::install_browser( ) {
		cm::CmScreen::sources_t sources{ };

		sources.m_ui       = &m_client->ui( );
		sources.m_store    = &m_client->store( );
		sources.m_config   = &m_client->config( );
		sources.m_events   = &m_client->events( );
		sources.m_attempts = &m_client->run( ).m_attempts;
		sources.m_actions  = browser_actions( );

		const bool installed = m_cm.install( sources );

		m_client->require( installed,
		                   "the challenge mode browser couldn't start: the UI refused its document or data" );
	}

	cm::cm_actions_t MenusPart::browser_actions( ) const {
		cm::cm_actions_t actions{ };
		actions.m_context = m_client;

		// start a chamber.
		actions.m_run_mode   = &play_in_run_mode;
		actions.m_play       = menus_callback< &MenusPart::play_from_browser >;
		actions.m_practice   = menus_callback< &MenusPart::practice_from_browser >;
		actions.m_coop_lobby = menus_callback< &MenusPart::host_in_lobby >;
		actions.m_partner    = menus_callback< &MenusPart::partner_here >;
		actions.m_watch      = menus_callback< &MenusPart::watch_pb >;

		// the switches under the panel.
		actions.m_feature     = menus_callback< &MenusPart::feature_switch >;
		actions.m_set_feature = member_callback< &Client::set_feature >;

		// the chamber's board.
		actions.m_board           = boards_callback< &boards::Boards::lookup >;
		actions.m_board_revision  = boards_callback< &boards::Boards::revision >;
		actions.m_board_history   = boards_callback< &boards::Boards::history >;
		actions.m_board_pending   = boards_callback< &boards::Boards::pending >;
		actions.m_board_hold      = boards_callback< &boards::Boards::hold >;
		actions.m_watch_run       = boards_callback< &boards::Boards::watch >;
		actions.m_watch_video     = boards_callback< &boards::Boards::watch_video >;
		actions.m_cancel_download = boards_callback< &boards::Boards::cancel_download >;
		actions.m_partner_offered = &partner_offered;
		actions.m_avatar          = lobby_callback< &MatchLobby::avatar >;

		// without the boards, the browser keeps its own panel only.
		if( m_client->feature_available( feature_t::leaderboards ) ) {
			actions.m_board_panel      = menus_callback< &MenusPart::board_panel >;
			actions.m_compare_run      = menus_callback< &MenusPart::compare_with_run >;
			actions.m_partner_ready    = menus_callback< &MenusPart::partner_ready >;
			actions.m_practice_partner = menus_callback< &MenusPart::practice_with_partner >;
		}

		return actions;
	}

	bool MenusPart::play_from_browser( const char* map ) {
		return_to_browser( );

		return m_client->run( ).play_chamber( map );
	}

	bool MenusPart::practice_from_browser( const char* map ) {
		return_to_browser( );
		m_client->set_mode( run_mode_t::practice );

		return m_client->run( ).play_chamber( map );
	}

	// a chamber started from the browser comes back to the browser.
	void MenusPart::return_to_browser( ) {
		m_cm_finish.set_chamber_list( cm::chamber_list_t::browser );
	}

	bool MenusPart::partner_here( ) const {
		const coop_role_t    role    = m_client->game_state( ).m_coop_role;
		const coop_partner_t partner = m_client->game( ).m_engine.coop_partner( );

		return cm::coop_partner_ready( role, partner );
	}

	// without a partner, the coop lobby hosts the chamber and starts the map.
	bool MenusPart::host_in_lobby( const char* map, bool practice ) {
		if( !m_client->feature_active( feature_t::coop_lobby ) )
			return false;

		return_to_browser( );

		if( practice )
			return practice_in_lobby( map );

		// a run may be held by the pre-run check first.
		preflight::start_t start{ };
		start.m_run     = menus_callback< &MenusPart::open_lobby >;
		start.m_context = m_client;
		start.m_target  = map;

		return m_preflight.start( start );
	}

	bool MenusPart::practice_in_lobby( const char* map ) {
		if( !m_client->coop( ).m_coop_lobby.open( map ) )
			return false;

		m_client->set_mode( run_mode_t::practice );
		return true;
	}

	bool MenusPart::open_lobby( const char* map, const char* ) {
		return m_client->coop( ).m_coop_lobby.open( map );
	}

	// plays the faster PB: the one on the boards or the local one.
	bool MenusPart::watch_pb( const char* map ) {
		if( m_boards.downloading( ) ) {
			m_client->ui( ).toast( "Another demo is still downloading", toast_t::info );
			return true;
		}

		demo_t             local{ };
		const bool         has_local   = m_client->demos( ).local_pb( map, local );
		const std::int32_t local_ticks = has_local ? local.m_ticks : no_time;

		// the boards only answer when theirs is faster.
		const bool boards_on = m_client->feature_active( feature_t::leaderboards );

		if( boards_on && m_boards.watch_own( map, local_ticks ) ) {
			m_client->ui( ).toast( "Getting your PB's demo from the boards", toast_t::info );
			return true;
		}

		return has_local && m_client->demos( ).play_local_pb( map );
	}

	int MenusPart::feature_switch( feature_t which, bool& available ) const {
		available = m_client->feature_available( which );

		return m_client->feature( which );
	}

	// -- a run on the board --

	void MenusPart::board_panel( const char* map, boards::board_panel_t& panel ) {
		m_boards.panel( map, panel, m_client->run( ).m_timer.comparison( ) );
	}

	// the timer's splits compare against this run from now on.
	bool MenusPart::compare_with_run( const char* map, std::int32_t row ) {
		if( !m_boards.compare( map, row ) )
			return false;

		m_client->run( ).m_timer.set_comparison( timer::comparison_t::board_run );
		return true;
	}

	// whether this run's demo can be played with: it has to be here, and say which robot it is.
	cm::partner_ready_t MenusPart::partner_ready( const char* map, std::int64_t demo ) {
		robot_t robot{ };

		switch( m_boards.demo_robot( map, demo, robot ) ) {
		case boards::run_status_t::ready:
			return cm::partner_ready_t::ready;

		case boards::run_status_t::downloading:
			return cm::partner_ready_t::waiting;

		default:
			return cm::partner_ready_t::failed;
		}
	}

	// the run's player becomes the recorded partner, and you play the other robot.
	bool MenusPart::practice_with_partner( const char* map, std::int64_t demo ) {
		robot_t partner{ };

		if( m_boards.demo_robot( map, demo, partner ) != boards::run_status_t::ready )
			return false;

		if( !m_boards.compare_demo( map, demo ) )
			return false;

		const bool blue = partner == robot_t::blue;

		m_client->run( ).m_timer.set_comparison( timer::comparison_t::board_run );
		m_client->coop( ).m_recorded_partner.set_player_robot( blue ? robot_t::orange : robot_t::blue );

		console_detail( "[p2sr] board: practice with the %s player of demo %lld on %s\n", blue ? "blue" : "orange",
		                static_cast< long long >( demo ), map );

		return_to_browser( );
		return m_client->coop( ).start_partner( map );
	}

	// -- the run-finished panel --

	// it takes the place of the stock scoreboard, which hide_cm_popup keeps closed.
	void MenusPart::install_finish( ) {
		cm::CmFinishScreen::sources_t sources{ };

		sources.m_ui      = &m_client->ui( );
		sources.m_events  = &m_client->events( );
		sources.m_actions = finish_actions( );
		sources.m_store   = &m_client->store( );
		sources.m_browser = m_cm.actions( );
		sources.m_boards  = &m_boards;
		sources.m_config  = &m_client->config( );

		const bool installed = m_cm_finish.install( sources ) &&
		                       m_client->events( ).add_listener< timer_finish_event_t >(
		                           menus_callback< &MenusPart::timer_finished >, m_client );

		m_client->require( installed, "the run-finished panel couldn't start: the UI refused its document or data" );
	}

	cm::finish_actions_t MenusPart::finish_actions( ) const {
		cm::finish_actions_t actions{ };
		actions.m_context = m_client;

		actions.m_restart = menus_callback< &MenusPart::restart_run >;
		actions.m_next    = menus_callback< &MenusPart::next_chamber >;
		actions.m_leave   = menus_callback< &MenusPart::leave_map >;
		actions.m_watch   = menus_callback< &MenusPart::watch_finished_demo >;

		actions.m_pause  = menus_callback< &MenusPart::pause_game >;
		actions.m_resume = menus_callback< &MenusPart::resume_game >;
		actions.m_paused = menus_callback< &MenusPart::m_pause_takeover, &PauseTakeover::game_ui_visible >;

		actions.m_comparison  = member_callback< &Client::run, &RunPart::m_timer, &timer::Timer::comparison_splits >;
		actions.m_watch_board = boards_callback< &boards::Boards::watch_demo >;
		actions.m_friend_ids  = lobby_callback< &MatchLobby::friend_ids >;
		actions.m_avatar      = lobby_callback< &MatchLobby::avatar >;

		return actions;
	}

	void MenusPart::timer_finished( const timer_finish_event_t& event ) {
		if( event.m_timer == timer_kind_t::challenge_mode )
			m_client->run( ).finish_opened( );
	}

	bool MenusPart::restart_run( ) {
		return m_client->run( ).request_restart( );
	}

	bool MenusPart::next_chamber( const char* map ) {
		// leaving to the menu ended the session with a recorded partner: this carries it on.
		if( m_client->coop( ).m_recorded_partner.left_to_menu( ) )
			return m_client->coop( ).start_partner( map );

		// starting a chamber sets the list it returns to; the session keeps the one it had.
		const cm::chamber_list_t list    = m_cm_finish.chamber_list( );
		const bool               started = m_cm.play_map( map );

		m_cm_finish.set_chamber_list( list );
		return started;
	}

	bool MenusPart::watch_finished_demo( const char* title ) {
		demos::Demos&     demos = m_client->demos( ).m_demos;
		const std::string path  = demos.finished_demo( );

		if( path.empty( ) )
			return false;

		// wait until the demo is in its folder.
		demos.flush( );

		const bool played = m_client->demos( ).m_cm_watch.play( path.c_str( ), title );

		if( played )
			console_detail( "[p2sr] run finished: watch demo plays: %s\n", path.c_str( ) );
		else
			console_print( "[p2sr] run finished: watch demo couldn't play: %s\n", path.c_str( ) );

		return played;
	}

	// pauses as the stock scoreboard does (docs/re/frontend.md). without the takeover the stock
	// pause menu would open over the panel, so then the game runs on.
	bool MenusPart::pause_game( ) {
		if( !m_pause_takeover.hooked( ) )
			return false;

		return m_client->run_command( "gameui_activate" );
	}
}
