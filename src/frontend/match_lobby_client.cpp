#include "match_lobby.h"

#include "bridge/engine_bridge.h"
#include "challenge_mode/cm_model.h"
#include "client.h"
#include "client_callbacks.h"
#include "console.h"
#include "coop/coop_lobby_screen.h"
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
		const sdk::ConVar* cheats = game( ).find_variable( "sv_cheats" );

		if( !cheats )
			return;

		// is this level a clean run?
		const bool clean = cm::clears_cheat_mark( client( ).mode( ), client( ).game_state( ), event.m_map, cheats->GetInt( ) );

		if( !clean || !cheat_marked( ) )
			return;

		// take the mark off the server, then off the session.
		if( game( ).clear_cheats_flagged( ) && clear_cheat_mark( ) )
			console_detail( "[p2sr] sv_cheats is off at the level's start, so the session's cheat mark is cleared\n" );
		else
			console_print( "[p2sr] the session's cheat mark couldn't be cleared; this level's end sends no result\n" );
	}
}
