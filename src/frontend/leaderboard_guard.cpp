#include "leaderboard_guard.h"

#include "callback.h"
#include "console.h"
#include "frontend_interface.h"
#include "game_modules.h"

namespace p2sr {

	LeaderboardGuard* LeaderboardGuard::m_instance{ };

	LeaderboardGuard::~LeaderboardGuard( ) {
		remove( );
	}

	bool LeaderboardGuard::install( const sources_t& sources ) {
		if( !sources.m_events || ( m_instance && m_instance != this ) )
			return false;

		remove( );

		m_sources  = sources;
		m_frames   = 0;
		m_kept     = 0;
		m_passed   = 0;
		m_instance = this;

		return m_sources.m_events->add_listener< frame_event_t >( member_callback< &LeaderboardGuard::on_frame >,
		                                                          this );
	}

	void LeaderboardGuard::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		m_UpdateLeaderboardData.remove( );

		if( m_instance == this )
			m_instance = nullptr;

		m_sources = { };
	}

	void LeaderboardGuard::hook_failed( const char* why ) {
		console_print( "[p2sr] leaderboard guard: %s\n", why );

		if( m_sources.m_failed )
			m_sources.m_failed( m_sources.m_context, why );
	}

	bool LeaderboardGuard::hook( ) {
		if( !m_UpdateLeaderboardData.install_in_table< &UpdateLeaderboardData >(
		        &sdk::PlayerLocal::UpdateLeaderboardData, sdk::matchmaking( ) ) ) {
			hook_failed( "PlayerLocal::UpdateLeaderboardData wasn't found in matchmaking; an illegal finish can't be kept "
			             "from the boards" );

			return false;
		}

		return true;
	}

	void LeaderboardGuard::on_frame( const frame_event_t& ) {
		if( m_frames++ % frontend::find_interval_frames != 0 )
			return;

		if( !sdk::matchmaking( ) )
			return;

		// it is loaded: hook it, and stop looking.
		m_sources.m_events->remove_listener< frame_event_t >( member_callback< &LeaderboardGuard::on_frame >, this );
		hook( );
	}

	// this runs once per finished chamber and player. it says what came of it either way, which the game
	// tests read.
	void LeaderboardGuard::UpdateLeaderboardData( sdk::PlayerLocal* player, sdk::KeyValues* finish ) {
		LeaderboardGuard* guard = m_instance;
		if( !guard || !m_UpdateLeaderboardData.installed( ) )
			return;

		// does the finish count?
		const char* why     = "the client couldn't tell whether the run counts";
		const bool  allowed = guard->m_sources.m_allowed &&
		                     guard->m_sources.m_allowed( guard->m_sources.m_context, why );
		if( !allowed ) {
			++guard->m_kept;
			console_print( "[p2sr] leaderboard guard: kept the finish from the boards (%s)\n",
			               why ? why : "not legal" );

			return;
		}

		// it does, so the game's own upload runs.
		++guard->m_passed;
		console_detail( "[p2sr] leaderboard guard: the game uploads the finish\n" );
		m_UpdateLeaderboardData.original( player, finish );
	}

}
