#include "match_lobby.h"

#include "bridge/engine_bridge.h"
#include "challenge_mode/cm_model.h"
#include "client.h"
#include "client_callbacks.h"
#include "console.h"
#include "coop/coop_lobby_screen.h"
#include "core_start.h"
#include "report.h"
#include "workshop_map.h"

// what the match session asks of the client, and what the client asks of the session as a level loads and starts.
namespace p2sr {
	using coop_lobby::CoopLobbyScreen;

	MatchLobby::MatchLobby( ) : SelfAdding{ "match_lobby", stage_t::menus } {
	}

	void MatchLobby::install( ) {
		if( !install( client_sources( ) ) ) {
			fail( "there is no room for its frame listener" );
			return;
		}

		listen< &MatchLobby::on_level_start >( );
		listen< &MatchLobby::on_map_loaded >( );
	}

	MatchLobby::sources_t MatchLobby::client_sources( ) const {
		sources_t sources{ };
		sources.m_context = &client( );
		sources.m_events  = &events( );
		sources.m_command = member_callback< &Client::run_command >;

		// what the screen hears.
		sources.m_changed      = component_callback< &CoopLobbyScreen::session_changed >;
		sources.m_disconnected = component_callback< &CoopLobbyScreen::partner_gone >;
		sources.m_coop         = engine_callback< &EngineBridge::search_paths, &SearchPaths::set_coop_session >;

		// found out on the game thread: the row goes off, and p2sr_status says why.
		sources.m_failed = component_callback< &CoopLobbyScreen::session_failed >;

		return sources;
	}

	// into the log file: it is still there when the player reports the run, and the console isn't.
	void MatchLobby::log_disconnect( const char* reason ) const {
		const game_state_t& state = client( ).game_state( );

		early_log( "%s", disconnect_line( reason, state.m_coop_role, state.m_map ).c_str( ) );
	}

	void MatchLobby::follow( ) {
		set_enabled( get< CoopLobbyScreen >( ).on( ) );
	}

	const char* MatchLobby::joined_workshop_map( ) const {
		const bool joined = connected( ) && m_state.m_role == lobby_role_t::guest;

		return joined && workshop_map( m_state.m_map ) ? m_state.m_map : nullptr;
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
