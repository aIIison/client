#include "leaderboard_guard.h"

#include "console.h"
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
		if( !supported( ) ) {
			fail( "this OS has no signature for the game's leaderboard upload; an illegal finish can't be kept from "
			      "the boards" );
			return false;
		}
		return m_sources.m_events->add_listener< frame_event_t >( &on_frame, this );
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

	// PlayerLocal is the one class with this method, so it has exactly one
	// vtable slot.
	bool LeaderboardGuard::hook( ) {
		const game::frontend_signatures_t& names = game::portal2_frontend_signatures( );
		const Module                       matchmaking{ names.matchmaking_module };
		const Address update = matchmaking ? matchmaking.find( names.player_local_update_leaderboard ) : Address{ };
		void**        slot   = update ? matchmaking.unique_slot( update ) : nullptr;
		if( !slot || !m_update.install( slot, reinterpret_cast< void* >( &UpdateLeaderboardData ) ) ) {
			fail( "PlayerLocal::UpdateLeaderboardData wasn't found in matchmaking; an illegal finish can't be kept "
			      "from the boards" );
			return false;
		}
		return true;
	}

	// until matchmaking is loaded, about once a second; then once.
	void LeaderboardGuard::on_frame( void* context, const frame_event_t& ) {
		auto* guard = static_cast< LeaderboardGuard* >( context );
		if( guard->m_frames++ % find_interval_frames != 0 )
			return;

		if( !Module{ game::portal2_frontend_signatures( ).matchmaking_module } )
			return;

		guard->m_sources.m_events->remove_listener< frame_event_t >( &on_frame, context );
		guard->hook( );
	}

	// one call per finished chamber and player: a line in the console and the
	// log either way, which the game tests read.
	void P2SR_THISCALL_HOOK LeaderboardGuard::UpdateLeaderboardData( void* self P2SR_EDX, void* key_values ) {
		using update_fn_t = void( P2SR_THISCALL* )( void*, void* );

		LeaderboardGuard* guard = m_instance;
		if( !guard || !guard->m_update.installed( ) )
			return;

		const char* why     = "the client couldn't tell whether the run counts";
		const bool  allowed = guard->m_sources.m_allowed &&
		                     guard->m_sources.m_allowed( guard->m_sources.m_context, why );
		if( !allowed ) {
			++guard->m_kept;
			console_print( "[p2sr] leaderboard guard: kept the finish from the boards (%s)\n",
			               why ? why : "not legal" );
			return;
		}

		++guard->m_passed;
		console_detail( "[p2sr] leaderboard guard: the game uploads the finish\n" );
		guard->m_update.previous< update_fn_t >( )( self, key_values );
	}

}
