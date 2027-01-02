#include "mods_commands.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "console.h"
#include "mods_screen.h"

namespace p2sr {
	namespace {
		// p2sr_test_modpacks_page: the page over whatever shows, for the test to click its switch.
		void page_command( const sdk::CCommand& ) {
			if( !g_client.get< mods::ModsScreen >( ).open( ) )
				console_print( "[p2sr] modpacks: the Mods & modpacks page isn't there\n" );
		}
	}

	ModsCommands::ModsCommands( ) : SelfAdding{ "mods_commands", stage_t::mods } {
	}

	void ModsCommands::first_frame( ) {
		if( client( ).test_mode( ) )
			game( ).add_command( "p2sr_test_modpacks_page", "Open the Mods & modpacks page (test mode only).", &page_command );
	}
}
