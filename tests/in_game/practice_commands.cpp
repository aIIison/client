#include "practice_commands.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "savestates/savestates.h"

namespace p2sr {
	namespace {
		// p2sr_test_no_memory: no new savestate from now on, as on a computer without the memory for it
		// (tests/game/instant_restart.ps1).
		void test_no_memory_command( const sdk::CCommand& ) {
			savestates::test_without_memory( );
		}
	}

	PracticeCommands::PracticeCommands( ) : SelfAdding{ "practice_commands", stage_t::mods } {
	}

	void PracticeCommands::first_frame( ) {
		if( !client( ).test_mode( ) )
			return;

		game( ).add_command( "p2sr_test_no_memory", "No memory for new savestates from now on (test mode only).",
		                     &test_no_memory_command );
	}
}
