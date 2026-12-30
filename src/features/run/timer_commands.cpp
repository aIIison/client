#include "timer.h"

#include "boards/boards.h"
#include "bridge/engine_bridge.h"
#include "client.h"
#include "command_arguments.h"
#include "console.h"
#include "hud/hud_timer.h"
#include "text.h"

#include <cstdint>

// p2sr_compare: what the timer's splits compare against.
namespace p2sr::timer {
	namespace {
		// run <row>: a row of the loaded chamber's board, as the Board tab's Compare picks it.
		bool pick_board_run( const char* map, const char* argument ) {
			std::int32_t row{ };

			if( parse_whole( argument, row ) && g_client.get< boards::Boards >( ).compare( map, row ) )
				return true;

			console_print( "[p2sr] compare: no row %s on the board of %s yet (a board not loaded yet is "
			               "asked for now)\n",
			               argument, map[ 0 ] ? map : "no map" );

			return false;
		}

		void print_comparison( const char* map ) {
			const Timer&             timer  = g_client.get< Timer >( );
			boards::Boards&          boards = g_client.get< boards::Boards >( );
			const hud::TimerElement& shown  = g_client.get< hud::TimerElement >( );

			char line[ 1024 ];

			// the run it compares against.
			format_comparison( timer, line, sizeof( line ) );
			console_print( "%s\n", line );

			// this attempt's splits.
			if( format_attempt_splits( timer, line, sizeof( line ) ) > 0 )
				console_print( "%s\n", line );

			// each coop player's.
			if( format_player_rows( timer, line, sizeof( line ) ) > 0 )
				console_print( "%s\n", line );

			// the board run and whether it is here yet.
			if( boards.board_run_status( map, timer.comparison( ), line, sizeof( line ) ) )
				console_print( "[p2sr] compare: board run %s\n", line );

			// what the HUD shows of it.
			const char* delta = shown.delta_text( );

			console_print( "[p2sr] compare: hud \"%s %s\" time %s delta %s\n", shown.comparison_text( ),
			               shown.comparison_time_text( ), shown.time_text( ), delta[ 0 ] ? delta : "none" );
		}

		void compare_command( const sdk::CCommand& command ) {
			Timer&      timer = g_client.get< Timer >( );
			const char* map   = timer.map( );

			// a row of the board.
			const bool picks_run = command.ArgC( ) > 2 && argument_is( command, 1, "run" );

			if( picks_run && !pick_board_run( map, command.Arg( 2 ) ) )
				return;

			// pb, best, wr or run.
			char       refused[ 1024 ];
			const bool picks = command.ArgC( ) > 1;

			if( picks && !compare_command( timer, command.Arg( 1 ), refused, sizeof( refused ) ) ) {
				console_print( "%s\n", refused );
				return;
			}

			// show what holds now.
			print_comparison( map );
		}
	}

	void Timer::first_frame( ) {
		game( ).add_word_command( "p2sr_compare", "Show or pick what the timer's splits compare against",
		                          "pb|best|wr|run [board row]", &compare_command );
	}
}
