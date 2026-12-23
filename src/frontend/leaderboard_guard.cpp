#include "leaderboard_guard.h"

#include "callback.h"
#include "console.h"
#include "frontend_interface.h"
#include "frontend_signatures.h"
#include "module.h"

namespace p2sr {

	LeaderboardGuard* LeaderboardGuard::m_instance{ };

	bool LeaderboardGuard::supported( ) noexcept {
		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );
		return names.matchmaking_module && names.player_local_update_leaderboard;
	}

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

		// the player should know when it can't guard anything.
		if( !supported( ) ) {
			fail( "this OS has no signature for the game's leaderboard upload; an illegal finish can't be kept from "
			      "the boards" );

			return false;
		}

		return m_sources.m_events->add_listener< frame_event_t >( member_callback< &LeaderboardGuard::on_frame >,
		                                                          this );
	}

	void LeaderboardGuard::remove( ) {
		if( m_sources.m_events )
			m_sources.m_events->remove_listeners( this );

		m_update.remove( );

		if( m_instance == this )
			m_instance = nullptr;

		m_sources = { };
	}

	void LeaderboardGuard::fail( const char* why ) {
		console_print( "[p2sr] leaderboard guard: %s\n", why );

		if( m_sources.m_failed )
			m_sources.m_failed( m_sources.m_context, why );
	}

	bool LeaderboardGuard::hook( ) {
		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );
		const Module                       matchmaking{ names.matchmaking_module };
		const Address update = matchmaking ? matchmaking.find( names.player_local_update_leaderboard ) : Address{ };

		// only PlayerLocal has this method, so it is in one vtable slot.
		void** slot = update ? matchmaking.unique_slot( update ) : nullptr;
		if( !slot || !m_update.install( slot, reinterpret_cast< void* >( &UpdateLeaderboardData ) ) ) {
			fail( "PlayerLocal::UpdateLeaderboardData wasn't found in matchmaking; an illegal finish can't be kept "
			      "from the boards" );

			return false;
		}

		return true;
	}

	void LeaderboardGuard::on_frame( const frame_event_t& ) {
		if( m_frames++ % frontend::find_interval_frames != 0 )
			return;

		if( !Module{ game::portal2_frontend_signatures( ).matchmaking_module } )
			return;

		// it is loaded: hook it, and stop looking.
		m_sources.m_events->remove_listener< frame_event_t >( member_callback< &LeaderboardGuard::on_frame >, this );
		hook( );
	}

	// this runs once per finished chamber and player. it says what came of it either way, which the game
	// tests read.
	void P2SR_THISCALL_HOOK LeaderboardGuard::UpdateLeaderboardData( void* self P2SR_EDX, void* key_values ) {
		using update_fn_t = void( P2SR_THISCALL* )( void*, void* );

		LeaderboardGuard* guard = m_instance;
		if( !guard || !guard->m_update.installed( ) )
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
		guard->m_update.previous< update_fn_t >( )( self, key_values );
	}

}
