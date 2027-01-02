#include "cm_finish_screen.h"

#include "boards/boards.h"
#include "client.h"
#include "console.h"
#include "demos/demos.h"
#include "hide_cm_popup.h"
#include "leaderboard_guard.h"
#include "match_lobby.h"
#include "recorded_partner/recorded_partner.h"
#include "run/timer.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>

// the run-finished screen opens at a challenge mode finish, in place of the stock scoreboard, which hide_cm_popup keeps
// closed.
namespace p2sr::cm {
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
}
