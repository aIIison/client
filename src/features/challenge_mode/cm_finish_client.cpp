#include "cm_finish_screen.h"

#include "boards/boards.h"
#include "boards/chamber_watch.h"
#include "client.h"
#include "client/menus_part.h"
#include "client/part_callbacks.h"
#include "client/run_part.h"
#include "cm_screen.h"
#include "console.h"
#include "demos/demos.h"
#include "match_lobby.h"
#include "recorded_partner/recorded_partner.h"
#include "run/timer.h"

#include <string>

// what the run-finished screen asks of the client. it takes the place of the stock scoreboard, which hide_cm_popup keeps
// closed.
namespace p2sr::cm {
	void CmFinishScreen::install( ) {
		sources_t sources{ };
		sources.m_actions = client_actions( );
		sources.m_store   = &store( );
		sources.m_browser = get< CmScreen >( ).actions( );
		sources.m_boards  = &get< boards::Boards >( );
		sources.m_config  = &config( );

		// it opens at a challenge mode finish.
		if( install( sources ) )
			listen< &CmFinishScreen::on_finish >( );
	}

	finish_actions_t CmFinishScreen::client_actions( ) const {
		using boards::Boards;

		finish_actions_t actions{ };
		client( ).menus( ).pause_behind( actions );

		// its buttons.
		actions.m_restart = component_callback< &CmFinishScreen::restart_run >;
		actions.m_next    = component_callback< &CmFinishScreen::next_chamber >;
		actions.m_leave   = menus_callback< &MenusPart::leave_map >;
		actions.m_watch   = component_callback< &CmFinishScreen::watch_demo >;

		// the run it compares with, and the players on the board.
		actions.m_comparison  = component_callback< &timer::Timer::comparison_splits >;
		actions.m_watch_board = component_callback< &Boards::watch_demo >;
		actions.m_friend_ids  = component_callback< &MatchLobby::friend_ids >;
		actions.m_avatar      = component_callback< &MatchLobby::avatar >;

		return actions;
	}

	void CmFinishScreen::on_finish( const timer_finish_event_t& event ) {
		if( event.m_timer == timer_kind_t::challenge_mode )
			client( ).run( ).finish_opened( );
	}

	bool CmFinishScreen::restart_run( ) {
		return client( ).run( ).request_restart( );
	}

	bool CmFinishScreen::next_chamber( const char* map ) {
		// leaving to the menu ended the session with a recorded partner: this carries it on.
		if( get< recorded_partner::RecordedPartner >( ).left_to_menu( ) )
			return get< recorded_partner::RecordedPartner >( ).start( map );

		// starting a chamber sets the list it returns to; the session keeps the one it had.
		const chamber_list_t list    = m_chamber_list;
		const bool           started = get< CmScreen >( ).play_map( map );
		m_chamber_list               = list;

		return started;
	}

	bool CmFinishScreen::watch_demo( const char* title ) {
		// wait until the demo is in its folder.
		demos::Demos& demos = get< demos::Demos >( );
		demos.flush( );

		// was this run recorded?
		const std::string path = demos.finished_demo( );

		if( path.empty( ) )
			return false;

		// play it, and say in the console whether that worked.
		const bool played = get< boards::ChamberWatch >( ).watch( ).play( path.c_str( ), title );

		if( played )
			console_detail( "[p2sr] run finished: watch demo plays: %s\n", path.c_str( ) );
		else
			console_print( "[p2sr] run finished: watch demo couldn't play: %s\n", path.c_str( ) );

		return played;
	}
}
