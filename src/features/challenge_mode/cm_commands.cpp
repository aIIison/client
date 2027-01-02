#include "bridge/engine_bridge.h"
#include "client.h"
#include "cm_screen.h"
#include "console.h"

// the challenge mode browser's console command, for development and the game tests.
namespace p2sr::cm {
	namespace {
		// p2sr_cm_play <map>: the browser's Play for one chamber (tests/game/cm_browser.cfg).
		void play_command( const sdk::CCommand& command ) {
			const char* map     = command.Arg( 1 );
			const bool  started = g_client.get< CmScreen >( ).play_map( map );

			console_print( started ? "[p2sr] cm browser: playing %s\n" : "[p2sr] cm browser: %s couldn't start\n",
			               map );
		}
	}

	void CmScreen::first_frame( ) {
		game( ).add_command( "p2sr_cm_play", "Play a chamber through the challenge mode browser: p2sr_cm_play <map>.",
		                     &play_command );
	}
}
