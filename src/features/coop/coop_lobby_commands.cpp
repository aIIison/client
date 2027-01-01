#include "coop_lobby_screen.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "command_arguments.h"
#include "console.h"
#include "match_lobby.h"

#include <cstddef>

// the coop lobby's command.
namespace p2sr::coop_lobby {
	namespace {
		void act_on_lobby( const sdk::CCommand& command ) {
			CoopLobbyScreen& lobby = g_client.get< CoopLobbyScreen >( );

			// hosts the chamber.
			if( argument_is( command, 1, "open" ) ) {
				const char* map    = command.ArgC( ) > 2 ? command.Arg( 2 ) : nullptr;
				const bool  opened = lobby.open( map );

				console_print( opened ? "[p2sr] coop lobby: open\n" : "[p2sr] coop lobby: couldn't open\n" );
				return;
			}

			// closes the screen and keeps the session.
			if( argument_is( command, 1, "close" ) ) {
				lobby.close( );
				return;
			}

			// leaves the session.
			if( argument_is( command, 1, "leave" ) ) {
				lobby.leave( );
				return;
			}

			// what the player's saved values say of the coop maps and taunts.
			if( argument_is( command, 1, "saved" ) ) {
				g_client.get< MatchLobby >( ).print_saved(
				    []( void*, const char* line ) { console_print( "[p2sr] %s\n", line ); }, nullptr );
				return;
			}

			// Reset progress: the first time only asks.
			if( argument_is( command, 1, "reset" ) ) {
				console_print( lobby.reset_progress( ) ? "[p2sr] coop lobby: resets\n" : "[p2sr] coop lobby: asks\n" );
				return;
			}

			// the main button.
			if( argument_is( command, 1, "start" ) )
				console_print( lobby.primary( ) ? "[p2sr] coop lobby: started\n"
				                                : "[p2sr] coop lobby: couldn't start\n" );
		}

		void print_lobby( ) {
			const CoopLobbyScreen& lobby = g_client.get< CoopLobbyScreen >( );

			// the match session.
			g_client.get< MatchLobby >( ).print_status(
			    []( void*, const char* line ) { console_print( "[p2sr] %s\n", line ); }, nullptr );

			// how many friends the invite list has, and how many show their picture.
			unsigned pictures{ };

			for( std::size_t row = 0; row < coop_lobby::CoopLobbyScreen::row_capacity; ++row ) {
				if( lobby.friend_avatar( row )[ 0 ] )
					++pictures;
			}

			console_print( "[p2sr] coop lobby invite list: %u friends, %u with a picture\n",
			               static_cast< unsigned >( lobby.friend_count( ) ), pictures );

			// the screen.
			console_print( "[p2sr] coop lobby screen: %s%s\n", lobby.showing( ) ? "open" : "closed",
			               lobby.returning( ) ? ", on the way back" : "" );
			console_print( "[p2sr]   %s\n", lobby.status( ).c_str( ) );
		}

		// p2sr_coop_lobby [open [map]|close|leave|start|reset|saved]: the action, then the lobby's
		// state (tests/game/coop_lobby.cfg, coop_partner_left.cfg).
		void coop_lobby_command( const sdk::CCommand& command ) {
			act_on_lobby( command );
			print_lobby( );
		}
	}

	void CoopLobbyScreen::first_frame( ) {
		game( ).add_word_command( "p2sr_coop_lobby", "Show the coop lobby's state, or act on it",
		                          "open [map]|close|leave|start|reset|saved", &coop_lobby_command );
	}
}
