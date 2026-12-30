#include "boards.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "console.h"
#include "run/timer.h"
#include "text.h"

#include <cstdint>

namespace p2sr::boards {
	namespace {
		// p2sr_test_you <board row> [map]: until the next level start, the runner of that
		// row is "you", so a test has a board run of its own (tests/game/pb_board.cfg).
		void test_you_command( const sdk::CCommand& command ) {
			// the map given, else the one loaded.
			const char* given = command.Arg( 2 );
			const char* map   = given[ 0 ] ? given : g_client.get< timer::Timer >( ).map( );

			// become that row's runner.
			std::int32_t row{ };
			const bool   found = parse_whole( command.Arg( 1 ), row ) && g_client.get< Boards >( ).be_row( map, row );

			console_print( found ? "[p2sr] test you: %s on the board of %s\n"
			                     : "[p2sr] test you: no row %s on the board of %s yet\n",
			               command.Arg( 1 ), map[ 0 ] ? map : "no map" );
		}
	}

	void Boards::first_frame( ) {
		if( client( ).test_mode( ) )
			game( ).add_command( "p2sr_test_you",
			                     "Be the runner of a board row of this chamber (test mode only): p2sr_test_you <row> [map].",
			                     &test_you_command );
	}
}
