#include "cm_screen.h"

#include "board_submit/board_submit.h"
#include "boards/boards.h"
#include "boards/chamber_watch.h"
#include "client.h"
#include "client_callbacks.h"
#include "cm_finish_screen.h"
#include "coop/coop_lobby_screen.h"
#include "demos/demos.h"
#include "match_lobby.h"
#include "practice/practice_screen.h"
#include "run/attempts.h"
#include "run/map_start.h"
#include "run/preflight_screen.h"
#include "run/run_mode.h"
#include "run/timer.h"

// what the challenge mode browser asks of the client: its chambers' starts, and their boards.
namespace p2sr::cm {
	void CmScreen::install( ) {
		sources_t sources{ };
		sources.m_store    = &store( );
		sources.m_config   = &config( );
		sources.m_attempts = &get< attempts::SessionStats >( );
		sources.m_actions  = client_actions( );

		install( sources );
	}

	cm_actions_t CmScreen::client_actions( ) const {
		using board_submit::BoardSubmit;
		using boards::Boards;

		cm_actions_t actions{ };
		actions.m_context = &client( );

		// start a chamber.
		actions.m_run_mode   = component_callback< &run_mode::RunMode::play_in_run_mode >;
		actions.m_play       = component_callback< &CmScreen::play_chamber >;
		actions.m_practice   = component_callback< &CmScreen::open_practice >;
		actions.m_coop_lobby = component_callback< &CmScreen::host_in_lobby >;
		actions.m_partner    = component_callback< &map_start::MapStart::partner_ready >;
		actions.m_watch      = component_callback< &CmScreen::watch_pb >;

		// the switches under the panel.
		actions.m_feature     = component_callback< &CmScreen::feature_switch >;
		actions.m_set_feature = member_callback< &Client::set_feature >;

		// the chamber's board.
		actions.m_board           = component_callback< &Boards::lookup >;
		actions.m_board_revision  = component_callback< &CmScreen::boards_revision >;
		actions.m_board_history   = component_callback< &Boards::history >;
		actions.m_submitted       = component_callback< &BoardSubmit::history_label >;
		actions.m_board_pending   = component_callback< &Boards::pending >;
		actions.m_board_hold      = component_callback< &CmScreen::hold_boards >;
		actions.m_watch_run       = component_callback< &Boards::watch >;
		actions.m_cancel_download = component_callback< &Boards::cancel_download >;
		actions.m_avatar          = component_callback< &MatchLobby::avatar >;

		// without the boards, the browser keeps its own panel only.
		if( get< Boards >( ).works( ) ) {
			actions.m_board_panel = component_callback< &CmScreen::read_board_panel >;
			actions.m_compare_run = component_callback< &CmScreen::compare_with_run >;
		}

		return actions;
	}

	// -- starting a chamber --

	bool CmScreen::play_chamber( const char* map ) {
		get< CmFinishScreen >( ).set_chamber_list( chamber_list_t::browser );

		return get< map_start::MapStart >( ).play_chamber( map );
	}

	// practice is set up on the Practice screen, which opens over the browser: Back shows it again.
	bool CmScreen::open_practice( const char* map ) {
		practice::PracticeScreen& practice = get< practice::PracticeScreen >( );

		// let in the answers the browser held back: the recorded partner may wait for one.
		get< boards::Boards >( ).hold( false );

		if( !practice.open_at( map ) )
			return false;

		// the browser's chambers are played in challenge mode.
		practice.set_challenge( true );
		return true;
	}

	// without a partner, the coop lobby hosts the chamber and starts the map.
	bool CmScreen::host_in_lobby( const char* map ) {
		// is the lobby switched on?
		if( !get< coop_lobby::CoopLobbyScreen >( ).on( ) )
			return false;

		get< CmFinishScreen >( ).set_chamber_list( chamber_list_t::browser );

		// it goes through the pre-run check first.
		return get< preflight::PreflightScreen >( ).start_checked( component_callback< &CmScreen::open_lobby_at >,
		                                                           map );
	}

	bool CmScreen::open_lobby_at( const char* map, const char* ) {
		return get< coop_lobby::CoopLobbyScreen >( ).open( map );
	}

	// plays the faster PB: the one on the boards or the local one.
	bool CmScreen::watch_pb( const char* map ) {
		boards::Boards& boards = get< boards::Boards >( );

		// one download at a time.
		if( boards.downloading( ) ) {
			notice( "Another demo is still downloading" );
			return true;
		}

		// is there a local PB?
		demo_t             local{ };
		const bool         has_local   = get< demos::Demos >( ).local_pb( map, local );
		const std::int32_t local_ticks = has_local ? local.m_ticks : no_time;

		// play the boards' PB: they only answer when theirs is faster.
		if( boards.on( ) && boards.watch_own( map, local_ticks ) ) {
			notice( "Getting your PB's demo from the boards" );
			return true;
		}

		// play the local one.
		return has_local && get< boards::ChamberWatch >( ).play_local_pb( map );
	}

	int CmScreen::feature_switch( feature_t which, bool& available ) const {
		available = client( ).feature_available( which );

		return client( ).feature( which );
	}

	// -- the boards --

	// the boards' answers wait while it lists times, but not under the Practice screen.
	void CmScreen::hold_boards( bool hold ) {
		const bool practice_over = get< practice::PracticeScreen >( ).showing( );

		get< boards::Boards >( ).hold( hold && !practice_over );
	}

	// it lists its boards and runs again when either has something new.
	std::uint32_t CmScreen::boards_revision( ) const {
		return get< boards::Boards >( ).revision( ) +
		       get< board_submit::BoardSubmit >( ).revision( );
	}

	void CmScreen::read_board_panel( const char* map, boards::board_panel_t& panel ) {
		get< boards::Boards >( ).panel( map, panel, get< timer::Timer >( ).comparison( ) );
	}

	// the timer's splits compare against this run from now on.
	bool CmScreen::compare_with_run( const char* map, std::int32_t row ) {
		// the boards need the run's splits first.
		if( !get< boards::Boards >( ).compare( map, row ) )
			return false;

		get< timer::Timer >( ).set_comparison( timer::comparison_t::board_run );
		return true;
	}
}
