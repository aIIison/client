#include "cm_finish_screen.h"

#include "boards/boards.h"
#include "boards/chamber_watch.h"
#include "client.h"
#include "client_callbacks.h"
#include "cm_screen.h"
#include "console.h"
#include "demos/demos.h"
#include "hide_cm_popup.h"
#include "leaderboard_guard.h"
#include "match_lobby.h"
#include "menus/game_menu.h"
#include "recorded_partner/recorded_partner.h"
#include "run/restart.h"
#include "run/timer.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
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
		get< menu::GameMenu >( ).pause_behind( actions );

		// its buttons.
		actions.m_restart = component_callback< &CmFinishScreen::restart_run >;
		actions.m_next    = component_callback< &CmFinishScreen::next_chamber >;
		actions.m_leave   = component_callback< &menu::GameMenu::leave_map >;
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
			open_finish( );
	}

	void CmFinishScreen::open_finish( ) {
		if( !finish_shows( ) )
			return;

		// each split's coop players.
		finish_players_t players{ };
		split_players( players );

		// turn the attempt into what the panel shows.
		finish_view_t view{ };
		build_finish( finish_input( players ), view );

		// the attempt's demo was filed at the game's finish, just before this.
		const bool can_watch = !get< demos::Demos >( ).finished_demo( ).empty( );

		// say it in the console, then show it.
		console_detail( "[p2sr] run finished: %s %s, %s; %s%s%s\n", view.m_name, view.m_time, view.m_status,
		                view.m_boards, view.m_partner_waited ? "; recorded partner waited " : "", view.m_partner_wait );

		open( view, can_watch );

		// it starts at the player's own pick, and a takeover compares with the WR.
		choose_comparison( static_cast< std::int32_t >( get< timer::Timer >( ).comparison( ) ) );
	}

	bool CmFinishScreen::finish_shows( ) const {
		// the stock scoreboard shows instead when hide_cm_popup is off.
		if( !get< HideCmPopup >( ).on( ) )
			return false;

		// a demo's finish isn't the player's.
		if( client( ).game_state( ).m_demo_playback )
			return false;

		// the timer may have ended the attempt another way.
		return get< timer::Timer >( ).state( ) == timer::timer_state_t::finished;
	}

	void CmFinishScreen::split_players( finish_players_t& players ) {
		const timer::Timer&        timer  = get< timer::Timer >( );
		const timer::live_split_t* splits = timer.checkpoints( );
		const std::size_t          count  = std::min< std::size_t >( players.size( ), timer.checkpoint_count( ) );

		for( std::size_t index = 0; index < count; ++index )
			timer.players( splits[ index ].m_split.m_name, players[ index ] );
	}

	finish_input_t CmFinishScreen::finish_input( const finish_players_t& players ) {
		// where the facts come from.
		const game_state_t& state   = client( ).game_state( );
		const timer::Timer& timer   = get< timer::Timer >( );
		boards::Boards&     boards  = get< boards::Boards >( );
		const auto&         partner = get< recorded_partner::RecordedPartner >( );
		const auto&         guard   = get< LeaderboardGuard >( );

		finish_input_t input{ };

		// the attempt.
		input.m_map         = timer.map( );
		input.m_ticks       = timer.ticks( );
		input.m_previous_pb = timer.pb_ticks( );
		input.m_saved       = timer.saved( );

		// its splits.
		input.m_splits      = timer.checkpoints( );
		input.m_split_count = timer.checkpoint_count( );
		input.m_players     = players.data( );
		input.m_sum_of_best = timer.chamber_sum_of_best( );

		// whether it goes to the boards. only this game's server reads its
		// session's cheat mark: a guest's copy decides nothing.
		input.m_check         = guard.upload_check( );
		input.m_cheat_session = state.m_server_visible && get< MatchLobby >( ).cheat_marked( );
		input.m_guarded       = guard.hooked( );

		// its place on the board.
		const bool boards_on = boards.works( );
		input.m_board_known  = boards_on && boards.lookup( input.m_map, input.m_board );

		// who played it.
		input.m_coop           = state.m_coop_role != coop_role_t::none;
		input.m_coop_guest     = timer.following( );
		input.m_partner_waited = partner.waited( );
		input.m_partner_sync   = partner.armed( ) ? &partner.waits( ) : nullptr;

		return input;
	}

	// -- its buttons --

	bool CmFinishScreen::restart_run( ) {
		return get< restart::Restart >( ).request_checked( );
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
