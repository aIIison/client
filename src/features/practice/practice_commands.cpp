#include "practice.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "command_arguments.h"
#include "console.h"
#include "savestates/savestates.h"

// the practice tools' console commands, which the player's binds run. each says why when it can't act.
namespace p2sr::practice {
	namespace {
		void run_action( const char* action, const sdk::CCommand& command ) {
			g_client.get< Practice >( ).action( action, command.Arg( 1 ) );
		}

		void save_command( const sdk::CCommand& command ) {
			run_action( "save_savestate", command );
		}

		void load_command( const sdk::CCommand& command ) {
			run_action( "load_savestate", command );
		}

		void mark_command( const sdk::CCommand& command ) {
			run_action( "save_bookmark", command );
		}

		void goto_command( const sdk::CCommand& command ) {
			run_action( "load_bookmark", command );
		}

		void timescale_command( const sdk::CCommand& command ) {
			run_action( "timescale", command );
		}

		// -- their old names, for the binds and cfgs that still have them --

		void bookmark_command( const sdk::CCommand& command ) {
			const auto arguments = arguments_of< 3 >( command );

			g_client.get< Practice >( ).bookmark( command.ArgC( ), arguments.data( ), &console_print_line, nullptr );
		}

		void savestate_command( const sdk::CCommand& command ) {
			const auto arguments = arguments_of< 3 >( command );

			g_client.get< Practice >( ).savestate( command.ArgC( ), arguments.data( ), &console_print_line, nullptr );
		}

		void noclip_command( const sdk::CCommand& command ) {
			const auto arguments = arguments_of< 2 >( command );

			g_client.get< Practice >( ).noclip( command.ArgC( ), arguments.data( ), &console_print_line, nullptr );
		}

		// one of the actions by its own name. Set slot serial still has no other command.
		void practice_command( const sdk::CCommand& command ) {
			const char* action = command.Arg( 1 );

			if( !g_client.get< Practice >( ).action( action ) )
				console_print( "[p2sr] p2sr_practice: no action %s\n", action );
		}

		// p2sr_test_no_memory: no new savestate from now on, as on a computer without the memory for it
		// (tests/game/instant_restart.ps1).
		void test_no_memory_command( const sdk::CCommand& ) {
			savestates::test_without_memory( );
		}
	}

	void Practice::first_frame( ) {
		constexpr const char* slots{ "1|2|3|4|5|6|7|8|9" };

		game( ).add_word_command( "p2sr_save", "Practice: save a savestate, to the slot in use without a number", slots,
		                          &save_command );

		game( ).add_word_command( "p2sr_load", "Practice: load a savestate, from the slot in use without a number",
		                          slots, &load_command );

		game( ).add_word_command( "p2sr_mark", "Practice: save a bookmark, to the slot in use without a number", slots,
		                          &mark_command );

		game( ).add_word_command( "p2sr_goto", "Practice: go to a bookmark, the slot in use without a number", slots,
		                          &goto_command );

		game( ).add_command( "p2sr_timescale",
		                     "Practice: the practice timescale on or off, or a speed: p2sr_timescale [0.1 to 10].",
		                     &timescale_command );

		// the names from before these were shortened (game_options/old_keys.h moves the binds).
		game( ).add_old_command( "p2sr_bookmark", "Now p2sr_mark and p2sr_goto.", &bookmark_command );
		game( ).add_old_command( "p2sr_savestate", "Now p2sr_save and p2sr_load.", &savestate_command );
		game( ).add_old_command( "p2sr_noclip", "Now the game's own noclip.", &noclip_command );
		game( ).add_old_command( "p2sr_practice", "Now a command for each action, such as p2sr_save.",
		                         &practice_command );

		if( client( ).test_mode( ) )
			game( ).add_command( "p2sr_test_no_memory", "No memory for new savestates from now on (test mode only).",
			                     &test_no_memory_command );
	}
}
