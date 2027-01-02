#include "match_lobby.h"

#include "bridge/engine_bridge.h"
#include "challenge_mode/cm_model.h"
#include "client.h"
#include "console.h"
#include "report.h"
#include "session_call.h"

#include <cstring>

// the mark a session keeps once sv_cheats was on in it, and how a clean level gets rid of it.
namespace p2sr {
	bool MatchLobby::cheat_marked( const sdk::key_symbols_t& symbols, const sdk::KeyValues* settings ) {
		return settings && sdk::find_key( symbols, settings, "game/sv_cheats" );
	}

	bool MatchLobby::cheat_marked( ) const {
		sdk::IMatchSession* current = m_subscription ? session( ) : nullptr;
		return current && cheat_marked( m_symbols, current->GetSessionSettings( ) );
	}

	bool MatchLobby::clear_cheat_mark( ) {
		sdk::IMatchSession* current = m_subscription ? session( ) : nullptr;
		if( !current || !cheat_marked( m_symbols, current->GetSessionSettings( ) ) )
			return current != nullptr;

		// a guest's settings follow its host's. an offline session has no system data.
		const sdk::KeyValues* system = current->GetSessionSystemData( );
		if( std::strcmp( sdk::key_text( m_symbols, system, "type" ), "client" ) == 0 )
			return false;

		// the session's own update takes it out.
		if( !call_with_tree( current->UpdateSessionSettings, m_symbols, "settings", cheat_mark_delete ) )
			return false;

		m_dirty = true;
		return !cheat_marked( m_symbols, current->GetSessionSettings( ) );
	}

	// once sv_cheats was on, the game marks the session for good, and no later level end sends a
	// result (docs/re/coop.md, "The session's cheat mark"). a clean level takes the mark away.
	void MatchLobby::on_level_start( const level_start_event_t& event ) {
		const sdk::ConVar*  cheats = game( ).find_variable( "sv_cheats" );
		const game_state_t& state  = client( ).game_state( );

		// is this level a clean run, and the session marked?
		mark_check_t check{ };
		check.m_role      = state.m_coop_role;
		check.m_session   = m_subscription && session( );
		check.m_marked    = cheat_marked( );
		check.m_clean_run = cheats && cm::clears_cheat_mark( client( ).mode( ), state, event.m_map, cheats->GetInt( ) );

		if( !check.m_clean_run || !check.m_marked ) {
			note_cheat_mark( check );
			return;
		}

		// take the mark off the server, then off the session.
		check.m_cleared = game( ).clear_cheats_flagged( ) && clear_cheat_mark( );
		note_cheat_mark( check );

		if( check.m_cleared )
			console_detail( "[p2sr] sv_cheats is off at the level's start, so the session's cheat mark is cleared\n" );
		else
			console_print( "[p2sr] the session's cheat mark couldn't be cleared; this level's end sends no result\n" );
	}

	void MatchLobby::on_map_loaded( const map_loaded_event_t& ) {
		m_mark_word = "none";
		m_mark_side = "none";
	}

	void MatchLobby::note_cheat_mark( const mark_check_t& check ) noexcept {
		// by coop_role_t.
		static constexpr const char* sides[]{ "sp", "coop_host", "coop_guest" };

		m_mark_side = sides[ static_cast< std::size_t >( check.m_role ) ];

		// the mark counts on the host's server, which a guest can't see.
		if( check.m_role == coop_role_t::guest || !check.m_session )
			m_mark_word = "unknown";
		else if( !check.m_marked )
			m_mark_word = "clean";
		else if( !check.m_clean_run )
			m_mark_word = "not_tried";
		else
			m_mark_word = check.m_cleared ? "cleared" : "failed";
	}

	void MatchLobby::report( Report& report ) const {
		report.state( "clear_cheat_mark", m_mark_word );
		report.value( "side", m_mark_side );
	}
}
