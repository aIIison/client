#include "board_submit_commands.h"

#include "board_submit/board_submit.h"
#include "bridge/engine_bridge.h"
#include "client.h"
#include "console.h"

#include <cstddef>
#include <cstdlib>

namespace p2sr {
	namespace {
		// p2sr_test_board_account <button>: a button of the boards account's row.
		void test_board_account_command( const sdk::CCommand& command ) {
			auto&      account = g_client.get< board_submit::BoardSubmit >( );
			const auto button  = static_cast< std::size_t >( std::atoi( command.Arg( 1 ) ) );

			console_print( "[p2sr] board submit: pressed \"%s\"\n", account.row( ).label( button ) );
			account.press( button );
		}
	}

	BoardSubmitCommands::BoardSubmitCommands( ) : SelfAdding{ "board_submit_commands", stage_t::mods } {
	}

	void BoardSubmitCommands::first_frame( ) {
		if( !client( ).test_mode( ) )
			return;

		game( ).add_command( "p2sr_test_board_account",
		                     "Press a button of the boards account's row, 0 for the one at the right (test mode only): "
		                     "p2sr_test_board_account <button>.",
		                     &test_board_account_command );
	}
}
