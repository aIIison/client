#include "practice.h"

#include "bridge/engine_bridge.h"
#include "client.h"
#include "command_arguments.h"
#include "console.h"
#include "practice_screen.h"

#include <string_view>

// the console commands of the practice tools, which the player's binds run, and of the Practice screen. each says why when
// it can't act.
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

		// -- the Practice screen's --

		// p2sr_practice_start <map> [cm|nocm]: the screen's Start.
		void start_command( const sdk::CCommand& command ) {
			auto&                  screen = g_client.get< PracticeScreen >( );
			const char*            map    = command.Arg( 1 );
			const std::string_view choice = command.Arg( 2 );

			// cm or nocm sets the screen's Challenge mode switch first.
			if( choice == "cm" || choice == "nocm" )
				screen.set_challenge( choice == "cm" );

			const bool started = screen.start_map( map );

			console_print( started ? "[p2sr] practice screen: starting %s\n"
			                       : "[p2sr] practice screen: %s couldn't start\n",
			               map );
		}

		// p2sr_practice_partner <map>: its Start with a recorded partner.
		void partner_command( const sdk::CCommand& command ) {
			const char* map     = command.Arg( 1 );
			const bool  started = g_client.get< PracticeScreen >( ).start_map( map, true );

			console_print( started ? "[p2sr] practice screen: starting %s with a recorded partner\n"
			                       : "[p2sr] practice screen: %s couldn't start with a recorded partner\n",
			               map );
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
	}

	void PracticeScreen::first_frame( ) {
		game( ).add_command( "p2sr_practice_start",
		                     "Start a map in practice through the Practice screen: p2sr_practice_start <map> [cm|nocm].",
		                     &start_command );

		game( ).add_command( "p2sr_practice_partner",
		                     "Start a coop map in practice with a recorded partner through the Practice screen: "
		                     "p2sr_practice_partner <map>.",
		                     &partner_command );
	}
}
