#include "run_part.h"

#include "boards/playback.h"
#include "console.h"
#include "coop/coop_link.h"
#include "game_options/game_options_screen.h"
#include "game_part.h"
#include "hud_part.h"
#include "menus_part.h"
#include "mod_loader.h"
#include "recorded_partner/test_drive.h"
#include "text.h"
#include "triggers/trigger_tools.h"
#include "viewsnaps/viewsnaps.h"

#include <cstdint>
#include <cstring>

namespace p2sr {

	namespace {
		// p2sr_test_you <board row> [map]: the runner of that row of the loaded
		// chamber's board, or the map's, is "you" until the next level start, so
		// a game test has a board run of its own (tests/game/pb_board.cfg).
		void P2SR_CDECL test_you_command( const sdk::CCommand& command ) {
			std::int32_t row{ };
			const char*  map = command.Arg( 2 )[ 0 ] ? command.Arg( 2 ) : g_client.run( ).m_timer.map( );
			const bool   ok  = parse_whole( command.Arg( 1 ), row ) && g_client.menus( ).m_boards.be_row( map, row );
			console_print( ok ? "[p2sr] test you: %s on the board of %s\n"
			                  : "[p2sr] test you: no row %s on the board of %s yet\n",
			               command.Arg( 1 ), map[ 0 ] ? map : "no map" );
		}

		// p2sr_compare: what the timer's splits compare against
		// (timer_compare); run <row> picks that row of the loaded chamber's
		// Board tab, as its Compare button does.
		void P2SR_CDECL compare_command( const sdk::CCommand& command ) {
			char        line[ 1024 ];
			const char* map = g_client.run( ).m_timer.map( );
			if( command.ArgC( ) > 2 && std::strcmp( command.Arg( 1 ), "run" ) == 0 ) {
				std::int32_t row{ };
				if( !parse_whole( command.Arg( 2 ), row ) || !g_client.menus( ).m_boards.compare( map, row ) ) {
					console_print( "[p2sr] compare: no row %s on the board of %s yet (a board not loaded yet is "
					               "asked for now)\n",
					               command.Arg( 2 ), map[ 0 ] ? map : "no map" );
					return;
				}
			}
			if( command.ArgC( ) > 1 &&
			    !timer::compare_command( g_client.run( ).m_timer, command.Arg( 1 ), line, sizeof( line ) ) ) {
				console_print( "%s\n", line );
				return;
			}
			timer::format_comparison( g_client.run( ).m_timer, line, sizeof( line ) );
			console_print( "%s\n", line );
			if( timer::format_attempt_splits( g_client.run( ).m_timer, line, sizeof( line ) ) > 0 )
				console_print( "%s\n", line );
			if( timer::format_player_rows( g_client.run( ).m_timer, line, sizeof( line ) ) > 0 )
				console_print( "%s\n", line );
			if( g_client.menus( ).m_boards.board_run_status( map, g_client.run( ).m_timer.comparison( ), line,
			                                                 sizeof( line ) ) )
				console_print( "[p2sr] compare: board run %s\n", line );
			// what the HUD shows of it: the label and target, the time and the delta.
			console_print( "[p2sr] compare: hud \"%s\" time %s delta %s\n", g_client.hud( ).m_hud.comparison_text( ),
			               g_client.hud( ).m_hud.time_text( ),
			               g_client.hud( ).m_hud.delta_text( )[ 0 ] ? g_client.hud( ).m_hud.delta_text( ) : "none" );
		}
	}

	void RunPart::add_commands( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		// p2sr_restart: what the Restart bind runs, answered by the restart feature.
		engine.add_command( "p2sr_restart", "Restart the challenge mode chamber the way the game's own Restart does.",
		                    []( const sdk::CCommand& ) { g_client.run( ).request_restart( ); } );

		engine.add_command(
		    "p2sr_compare",
		    "Show or pick what the timer's splits compare against: p2sr_compare [pb|best|wr|run [board row]].",
		    &compare_command );

		if( !m_client->test_mode( ) )
			return;

		engine.add_command( "p2sr_test_you",
		                    "Be the runner of a board row of this chamber (test mode only): p2sr_test_you <row> [map].",
		                    &test_you_command );
	}
}
