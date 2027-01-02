#include "fullgame_commands.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "console.h"
#include "fullgame/fullgame_screen.h"

namespace p2sr::fullgame {
	namespace {
		// p2sr_fullgame_new: the screen's Play (tests/game/fullgame_menu.cfg).
		void new_command( const sdk::CCommand& ) {
			const bool started = g_client.get< FullgameScreen >( ).play( );

			console_print( started ? "[p2sr] fullgame screen: playing\n"
			                       : "[p2sr] fullgame screen: the run couldn't start\n" );
		}
	}

	FullgameCommands::FullgameCommands( ) : SelfAdding{ "fullgame_commands", stage_t::mods } {
	}

	void FullgameCommands::first_frame( ) {
		if( !client( ).test_mode( ) )
			return;

		game( ).add_command( "p2sr_fullgame_new",
		                     "Play the selected category through the Full game screen (test mode only).", &new_command );
	}
}
