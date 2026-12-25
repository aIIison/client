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
#include <cstdio>
#include <string>

// the challenge mode browser and the run-finished panel: what their buttons do.
namespace p2sr {

	namespace {
		template < auto function >
		constexpr auto lobby_callback = member_callback< &Client::coop, &CoopPart::m_match_lobby, function >;
	}

	// -- the browser --

	void MenusPart::install_browser( ) {
		cm::CmScreen::sources_t sources{ };

		// what the browser works with.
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
		actions.m_run_mode   = menus_callback< &MenusPart::play_in_run_mode >;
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
		actions.m_board_hold      = menus_callback< &MenusPart::hold_boards >;
		actions.m_watch_run       = boards_callback< &boards::Boards::watch >;
		actions.m_watch_video     = boards_callback< &boards::Boards::watch_video >;
		actions.m_cancel_download = boards_callback< &boards::Boards::cancel_download >;
		actions.m_avatar          = lobby_callback< &MatchLobby::avatar >;

		// without the boards, the browser keeps its own panel only.
		if( m_client->feature_available( feature_t::leaderboards ) ) {
			actions.m_board_panel = menus_callback< &MenusPart::board_panel >;
			actions.m_compare_run = menus_callback< &MenusPart::compare_with_run >;
		}

		return actions;
	}

	bool MenusPart::play_from_browser( const char* map ) {
		return_to_browser( );

		return m_client->run( ).play_chamber( map );
	}

	// practice is set up on the Practice screen, which opens over the browser: Back shows it again.
	bool MenusPart::practice_from_browser( const char* map ) {
		// let in the answers the browser held back: the recorded partner may wait for one.
		m_boards.hold( false );

		if( !m_practice.open_at( map ) )
			return false;

		// the browser's chambers are played in challenge mode.
		m_practice.set_challenge( true );
		return true;
	}

	// the browser holds the boards' answers while it lists times, but not under the Practice screen.
	void MenusPart::hold_boards( bool hold ) {
		m_boards.hold( hold && !m_practice.showing( ) );
	}

	// without a partner, the coop lobby hosts the chamber and starts the map.
	bool MenusPart::host_in_lobby( const char* map ) {
		// is the lobby switched on?
		if( !m_client->feature_active( feature_t::coop_lobby ) )
			return false;

		return_to_browser( );

		// it goes through the pre-run check first.
		return start_checked( menus_callback< &MenusPart::open_lobby >, map );
	}

	bool MenusPart::open_lobby( const char* map, const char* ) {
		return m_client->coop( ).m_coop_lobby.open( map );
	}

	// plays the faster PB: the one on the boards or the local one.
	bool MenusPart::watch_pb( const char* map ) {
		// one download at a time.
		if( m_boards.downloading( ) ) {
			m_client->ui( ).toast( "Another demo is still downloading", toast_t::info );
			return true;
		}

		// is there a local PB?
		demo_t             local{ };
		const bool         has_local   = m_client->demos( ).local_pb( map, local );
		const std::int32_t local_ticks = has_local ? local.m_ticks : no_time;

		// play the boards' PB: they only answer when theirs is faster.
		const bool boards_on = m_client->feature_active( feature_t::leaderboards );

		if( boards_on && m_boards.watch_own( map, local_ticks ) ) {
			m_client->ui( ).toast( "Getting your PB's demo from the boards", toast_t::info );
			return true;
		}

		// play the local one.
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
		// the boards need the run's splits first.
		if( !m_boards.compare( map, row ) )
			return false;

		m_client->run( ).m_timer.set_comparison( timer::comparison_t::board_run );
		return true;
	}

	// -- the run-finished panel --

	// it takes the place of the stock scoreboard, which hide_cm_popup keeps closed.
	void MenusPart::install_finish( ) {
		cm::CmFinishScreen::sources_t sources{ };

		// what the panel works with.
		sources.m_ui      = &m_client->ui( );
		sources.m_events  = &m_client->events( );
		sources.m_actions = finish_actions( );
		sources.m_store   = &m_client->store( );
		sources.m_browser = m_cm.actions( );
		sources.m_boards  = &m_boards;
		sources.m_config  = &m_client->config( );

		// the panel, then the timers' finish: it opens at a challenge mode one.
		const bool installed = m_cm_finish.install( sources ) &&
		                       m_client->events( ).add_listener< timer_finish_event_t >(
		                           menus_callback< &MenusPart::timer_finished >, m_client );

		m_client->require( installed, "the run-finished panel couldn't start: the UI refused its document or data" );
	}

	cm::finish_actions_t MenusPart::finish_actions( ) const {
		cm::finish_actions_t actions{ };
		pause_behind( actions );

		// its buttons.
		actions.m_restart = menus_callback< &MenusPart::restart_run >;
		actions.m_next    = menus_callback< &MenusPart::next_chamber >;
		actions.m_leave   = menus_callback< &MenusPart::leave_map >;
		actions.m_watch   = menus_callback< &MenusPart::watch_finished_demo >;

		// the run it compares with, and the players on the board.
		actions.m_comparison  = member_callback< &Client::run, &RunPart::m_timer, &timer::Timer::comparison_splits >;
		actions.m_watch_board = boards_callback< &boards::Boards::watch_demo >;
		actions.m_friend_ids  = lobby_callback< &MatchLobby::friend_ids >;
		actions.m_avatar      = lobby_callback< &MatchLobby::avatar >;

		return actions;
	}

	void MenusPart::pause_behind( pause_actions_t& actions ) const {
		actions.m_context = m_client;
		actions.m_pause   = menus_callback< &MenusPart::pause_game >;
		actions.m_resume  = menus_callback< &MenusPart::resume_game >;
		actions.m_paused  = menus_callback< &MenusPart::m_pause_takeover, &PauseTakeover::game_ui_visible >;
	}

	void MenusPart::timer_finished( const timer_finish_event_t& event ) {
		if( event.m_timer == timer_kind_t::challenge_mode ) {
			m_client->run( ).finish_opened( );
			return;
		}

		// a full game run has no panel, so one that doesn't count says so here.
		const fullgame::Timer& timer = m_client->run( ).m_fullgame;
		const char*            why   = cm::not_counted_reason( timer.practice( ), timer.not_legal( ) );
		if( !why && timer.skipped_map( ) )
			why = "it skipped a map. Start again on the first one";

		if( !why )
			return;

		char text[ 96 ];
		std::snprintf( text, sizeof( text ), "This run doesn't count: %s", why );

		m_client->ui( ).toast( text, toast_t::warning );
		console_detail( "[p2sr] %s\n", text );
	}

	bool MenusPart::restart_run( ) {
		return m_client->run( ).request_restart( );
	}

	// the panel may still hold the pause.
	bool MenusPart::restart_workshop_map( ) {
		return m_client->run( ).request_restart( RunPart::restart_t::resume_and_reload );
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

		// was this run recorded?
		if( path.empty( ) )
			return false;

		// wait until the demo is in its folder.
		demos.flush( );

		// play it, and say in the console whether that worked.
		const bool played = m_client->demos( ).m_cm_watch.play( path.c_str( ), title );

		if( played )
			console_detail( "[p2sr] run finished: watch demo plays: %s\n", path.c_str( ) );
		else
			console_print( "[p2sr] run finished: watch demo couldn't play: %s\n", path.c_str( ) );

		return played;
	}

	// -- the panel at a workshop map's end --

	void MenusPart::install_workshop_finish( ) {
		workshop::finish_actions_t actions{ };
		pause_behind( actions );

		// its buttons. nothing knows a map after this one, so Next map has none.
		actions.m_restart = menus_callback< &MenusPart::restart_workshop_map >;
		actions.m_leave   = menus_callback< &MenusPart::leave_map >;

		const bool installed = m_workshop_finish.install( &m_client->ui( ), &m_client->events( ), actions );

		m_client->require( installed,
		                   "the panel at a workshop map's end couldn't start: the UI refused its document or data" );
	}
}
