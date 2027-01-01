#include "game_state.h"
#include "match_lobby.h"
#include "tests.h"

#include <cstdio>
#include <string>

// why the engine left a map: what the client makes of its text, and what of it goes into the log.
namespace p2sr::tests {
	namespace {
		// the engine's disconnect reasons, as the engine, the server
		// and a disconnect command word them (docs/re/coop_lobby.md).
		bool test_disconnect_reason( ) {
			return MatchLobby::disconnect_reason( "Partner disconnected" ) == disconnect_reason_t::partner_left &&
			       MatchLobby::disconnect_reason( "partner disconnected.\n" ) == disconnect_reason_t::partner_left &&
			       MatchLobby::disconnect_reason( "Connection to server timed out." ) ==
			           disconnect_reason_t::connection_lost &&
			       MatchLobby::disconnect_reason( "Server shutting down.\n" ) == disconnect_reason_t::server_shutdown &&
			       MatchLobby::disconnect_reason( "Kicked by Console.\n" ) == disconnect_reason_t::other &&
			       MatchLobby::disconnect_reason( "" ) == disconnect_reason_t::other &&
			       MatchLobby::disconnect_reason( nullptr ) == disconnect_reason_t::other;
		}

		// the game's words, the role and the map are in the log.
		bool test_disconnect_line( ) {
			const std::string commands = MatchLobby::disconnect_line( "#GameUI_Disconnect_TooManyCommands", coop_role_t::host, "mp_coop_doors" );
			const std::string timeout  = MatchLobby::disconnect_line( "Connection to server timed out.", coop_role_t::guest, "mp_coop_fan" );

			return commands == "[p2sr] the engine left the map: #GameUI_Disconnect_TooManyCommands (role host, map mp_coop_doors)" &&
			       timeout == "[p2sr] the engine left the map: Connection to server timed out (role guest, map mp_coop_fan)";
		}

		// a player's name beside them isn't, nor a text that a player wrote.
		bool test_disconnect_line_private( ) {
			for( const char* text : { "Somebody timed out", "Kicked by Somebody : Somebody", "Somebody overflowed reliable channel", "Somebody", "test", "" } ) {
				const std::string line = MatchLobby::disconnect_line( text, coop_role_t::host, "mp_coop_doors" );

				if( line.find( "Somebody" ) != std::string::npos || line.find( "test" ) != std::string::npos ) {
					std::printf( "  %s\n", line.c_str( ) );
					return false;
				}
			}

			const std::string own = MatchLobby::disconnect_line( nullptr, coop_role_t::none, "sp_a1_intro1" );

			return own == "[p2sr] the engine left the map: a text that isn't the game's own (role none, map sp_a1_intro1)";
		}

		constexpr test_t tests[]{
		    { "match lobby disconnect reasons", &test_disconnect_reason },
		    { "match lobby disconnect line", &test_disconnect_line },
		    { "match lobby disconnect line private", &test_disconnect_line_private },
		};
	}

	const add_tests_t add{ tests };
}
