#include "lobby_gate.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "client_callbacks.h"
#include "command_arguments.h"
#include "console.h"
#include "coop_lobby_screen.h"
#include "match_lobby.h"
#include "partner_session/partner_session.h"
#include "test_session.h"
#include "ui.h"

#include <cstdlib>

// what the gate asks of the client, and its command for the tests.
namespace p2sr::coop_lobby {
	namespace {
		// p2sr_test_lobby host|invite|session|off: asks for a lobby or accepts an invite that stops short of a real one,
		// or has a match session there (tests/game/amc_session_lobby.cfg). pair <folder>|join|leave|finish: a session with the other
		// copy of the game on this computer (tests/game/coop_run_start.ps1).
		void test_lobby_command( const sdk::CCommand& command ) {
			using test_lobby_t = LobbyGate::test_lobby_t;
			LobbyGate& gate    = g_client.get< LobbyGate >( );

			if( argument_is( command, 1, "pair" ) ) {
				// scripts/coop_test.ps1 starts the host's server there, unless it was told another port.
				const int  port   = command.ArgC( ) > 3 ? std::atoi( command.Arg( 3 ) ) : 27215;
				const bool paired = command.ArgC( ) > 2 &&
				                    g_client.get< TestSession >( ).pair( command.Arg( 2 ), port );
				console_print( paired ? "[p2sr] test session: on\n" : "[p2sr] test session: it needs a folder\n" );
				return;
			}

			if( argument_is( command, 1, "finish" ) ) {
				g_client.get< TestSession >( ).finish_every_map( );
				return;
			}

			if( argument_is( command, 1, "join" ) ) {
				gate.join( 1 );
				return;
			}

			if( argument_is( command, 1, "leave" ) ) {
				g_client.get< TestSession >( ).leave( );
				return;
			}

			const bool host   = argument_is( command, 1, "host" );
			const bool invite = argument_is( command, 1, "invite" );

			if( argument_is( command, 1, "session" ) )
				gate.pretend( test_lobby_t::session );
			else
				gate.pretend( host || invite ? test_lobby_t::lobby : test_lobby_t::off );

			// any number does for a lobby nobody joins.
			if( host )
				gate.host( "mp_coop_doors", lobby_mode_t::challenge );
			else if( invite )
				gate.join( 1 );
		}
	}

	void LobbyGate::install( ) {
		if( !install( client_sources( ) ) )
			fail( "there is no room for its frame listener" );
	}

	// a full run with a recorded partner ends, and its map is left, before there is a session.
	LobbyGate::sources_t LobbyGate::client_sources( ) const {
		sources_t sources{ };
		sources.m_events  = &events( );
		sources.m_context = &client( );

		// the level.
		sources.m_holds = component_callback< &partner_session::PartnerSession::holds_level >;
		sources.m_leave = component_callback< &partner_session::PartnerSession::leave_level >;

		// the lobby after it.
		sources.m_host   = component_callback< &LobbyGate::open_lobby >;
		sources.m_join   = component_callback< &LobbyGate::accept_invite >;
		sources.m_show   = component_callback< &LobbyGate::show_lobby >;
		sources.m_notice = &show_toast< toast_t::info >;

		return sources;
	}

	bool LobbyGate::open_lobby( const char* map, lobby_mode_t mode ) {
		if( TestSession& test = get< TestSession >( ); test.on( ) )
			return test.host( map, mode );

		if( m_test_lobby == test_lobby_t::off )
			return get< MatchLobby >( ).host( map, mode );

		console_print( "[p2sr] test: a lobby on %s would open now\n", map );
		return true;
	}

	bool LobbyGate::accept_invite( std::uint64_t lobby ) {
		if( TestSession& test = get< TestSession >( ); test.on( ) )
			return test.join( );

		if( m_test_lobby == test_lobby_t::off )
			return get< MatchLobby >( ).join( lobby );

		console_print( "[p2sr] test: an invite would be accepted now\n" );
		return true;
	}

	bool LobbyGate::show_lobby( ) {
		if( get< MatchLobby >( ).state( ).m_role == lobby_role_t::none )
			return false;

		get< CoopLobbyScreen >( ).open( );
		return true;
	}

	void LobbyGate::first_frame( ) {
		if( client( ).test_mode( ) )
			game( ).add_word_command( "p2sr_test_lobby",
			                          "Ask for a coop lobby that never opens, or fake a match session (test mode only)",
			                          "host|invite|session|pair <folder> [port]|join|leave|finish|off", &test_lobby_command );
	}
}
