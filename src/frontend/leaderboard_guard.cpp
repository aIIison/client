#include "leaderboard_guard.h"

#include "callback.h"
#include "client.h"
#include "console.h"
#include "frontend_interface.h"
#include "game_modules.h"
#include "run/timer.h"

#include <cstdio>

namespace p2sr {

	LeaderboardGuard* LeaderboardGuard::m_instance{ };

	LeaderboardGuard::LeaderboardGuard( ) : SelfAdding{ "leaderboard_guard", stage_t::timer } {
		after< timer::Timer >( );
	}

	LeaderboardGuard::~LeaderboardGuard( ) {
		remove( );
	}

	void LeaderboardGuard::install( ) {
		const bool room = !m_instance && events( ).add_listener< frame_event_t >(
		                                     member_callback< &LeaderboardGuard::on_frame >, this );
		if( !room ) {
			fail( "it couldn't start: the game's own upload can't be blocked" );
			return;
		}

		m_frames   = 0;
		m_kept     = 0;
		m_passed   = 0;
		m_instance = this;
	}

	void LeaderboardGuard::remove( ) {
		if( m_instance != this )
			return;

		m_UpdateLeaderboardData.remove( );
		m_instance = nullptr;
	}

	void LeaderboardGuard::on_frame( const frame_event_t& ) {
		if( m_frames++ % frontend::find_interval_frames != 0 )
			return;

		if( !sdk::matchmaking( ) )
			return;

		// it is loaded: hook it, and stop looking.
		events( ).remove_listener< frame_event_t >( member_callback< &LeaderboardGuard::on_frame >, this );
		hook( );
	}

	void LeaderboardGuard::hook( ) {
		if( m_UpdateLeaderboardData.install_in_table< &UpdateLeaderboardData >(
		        &sdk::PlayerLocal::UpdateLeaderboardData, sdk::matchmaking( ) ) )
			return;

		const char* const why = "leaderboard guard: PlayerLocal::UpdateLeaderboardData wasn't found in matchmaking; an "
		                        "illegal finish can't be kept from the boards";

		console_print( "[p2sr] %s\n", why );
		client( ).require( false, why );
	}

	// this runs once per finished chamber and player. it says what came of it either way, which the game
	// tests read.
	void LeaderboardGuard::UpdateLeaderboardData( sdk::PlayerLocal* player, sdk::KeyValues* finish ) {
		LeaderboardGuard* guard = m_instance;
		if( !guard || !m_UpdateLeaderboardData.installed( ) )
			return;

		// does the finish count? never in test mode.
		const char* why{ };

		if( !cm::may_upload( guard->upload_check( ), why ) ) {
			++guard->m_kept;
			console_print( "[p2sr] leaderboard guard: kept the finish from the boards (%s)\n", why );

			return;
		}

		// it does, so the game's own upload runs.
		++guard->m_passed;
		console_detail( "[p2sr] leaderboard guard: the game uploads the finish\n" );
		m_UpdateLeaderboardData.original( player, finish );
	}

	cm::upload_check_t LeaderboardGuard::upload_check( ) const {
		const timer::Timer& timer   = get< timer::Timer >( );
		const bool          attempt = timer.state( ) != timer::timer_state_t::idle;

		return { client( ).test_mode( ), attempt, timer.practice( ), timer.not_legal( ) };
	}

	std::string LeaderboardGuard::status( ) const {
		const char* why{ };
		const bool  counts = cm::may_upload( upload_check( ), why );

		char line[ 400 ];
		std::snprintf( line, sizeof( line ),
		               "leaderboard guard: %s; this attempt: %s; %u kept from the boards, %u let through",
		               hooked( ) ? "hooked" : "not hooked, the game's own upload can't be blocked",
		               counts ? "may go to the boards" : why, static_cast< unsigned >( m_kept ),
		               static_cast< unsigned >( m_passed ) );

		return line;
	}

}
