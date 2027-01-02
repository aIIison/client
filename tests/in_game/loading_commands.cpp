#include "loading_commands.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "clock.h"
#include "console.h"
#include "loading/game_restart.h"
#include "loading/resume.h"

#include <cstring>
#include <string>

namespace p2sr {
	namespace {
		// the next start runs this script in place of this one's. the restart has just written what it goes back to.
		void name_next_script( const char* script ) {
			const std::string&     folder = g_client.user_data( );
			game_restart::resume_t resume;

			if( !game_restart::take( folder, unix_time( ), resume ) )
				return;

			resume.m_test_script = script;
			game_restart::put( folder, resume );
		}

		// p2sr_test_restart <runs|instant> [script]: the badge's restart (tests/game/game_restart.ps1).
		void test_restart_command( const sdk::CCommand& command ) {
			const bool instant = std::strcmp( command.Arg( 1 ), "instant" ) == 0;

			if( !instant && std::strcmp( command.Arg( 1 ), "runs" ) != 0 ) {
				console_print( "[p2sr] usage: p2sr_test_restart <runs|instant> [next script]\n" );
				return;
			}

			const bool restarts = g_client.get< game_restart::GameRestart >( ).restart( instant );

			if( restarts && command.ArgC( ) >= 3 )
				name_next_script( command.Arg( 2 ) );
		}
	}

	LoadingCommands::LoadingCommands( ) : SelfAdding{ "loading_commands", stage_t::mods } {
	}

	void LoadingCommands::first_frame( ) {
		if( !client( ).test_mode( ) )
			return;

		game( ).add_command( "p2sr_test_restart",
		                     "Restart the game for runs or with instant savestates (test mode only): "
		                     "p2sr_test_restart <runs|instant> [next script].",
		                     &test_restart_command );
	}
}
