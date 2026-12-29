#include "run_part.h"

#include "command_arguments.h"
#include "console.h"
#include "game_part.h"
#include "hud/hud_timer.h"
#include "menus_part.h"
#include "mod_loader.h"
#include "text.h"

#include <cstdint>

namespace p2sr {

	namespace {
		// p2sr_restart: what the Restart bind runs; with full, the Reload level bind.
		void restart_command( const sdk::CCommand& command ) {
			const bool reload = argument_is( command, 1, "full" );

			g_client.run( ).request_restart( reload ? RunPart::restart_t::reload : RunPart::restart_t::quick );
		}

		void mode_command( const sdk::CCommand& command ) {
			run_mode::RunMode& run_mode = g_client.run( ).m_run_mode;
			run_mode.mode_command( command.ArgC( ), command.Arg( 1 ), &console_print_line, nullptr );
		}

		// p2sr_takeover: what the Take over bind runs. game tests also print the points, and pick one by its number.
		void takeover_command( const sdk::CCommand& command ) {
			takeover::Takeover& takeover = g_client.run( ).m_takeover;

			if( command.ArgC( ) < 2 ) {
				takeover.press( );
				return;
			}

			Config&                 config  = g_client.config( );
			const setting_choice_t* choices = takeover.points( ).choices( );
			std::int32_t            picked{ -1 };

			parse_whole( command.Arg( 1 ), picked );

			for( std::size_t index = 0; index < takeover::PointList::choice_count && choices[ index ].m_id; ++index ) {
				console_print( "[p2sr] takeover: %zu %s\n", index, choices[ index ].m_label );

				if( static_cast< std::int32_t >( index ) == picked )
					config.set_text( config.find( takeover::point_setting ), choices[ index ].m_id );
			}
		}

		// -- p2sr_compare: what the timer's splits compare against --

		// run <row>: a row of the loaded chamber's board, as the Board tab's Compare picks it.
		bool pick_board_run( const char* map, const char* argument ) {
			std::int32_t row{ };

			if( parse_whole( argument, row ) && g_client.menus( ).m_boards.compare( map, row ) )
				return true;

			console_print( "[p2sr] compare: no row %s on the board of %s yet (a board not loaded yet is "
			               "asked for now)\n",
			               argument, map[ 0 ] ? map : "no map" );

			return false;
		}

		void print_comparison( const char* map ) {
			const timer::Timer&      timer  = g_client.run( ).m_timer;
			boards::Boards&          boards = g_client.menus( ).m_boards;
			const hud::TimerElement& shown  = g_client.get< hud::TimerElement >( );

			char line[ 1024 ];

			// the run it compares against.
			timer::format_comparison( timer, line, sizeof( line ) );
			console_print( "%s\n", line );

			// this attempt's splits.
			if( timer::format_attempt_splits( timer, line, sizeof( line ) ) > 0 )
				console_print( "%s\n", line );

			// each coop player's.
			if( timer::format_player_rows( timer, line, sizeof( line ) ) > 0 )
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
			timer::Timer& timer = g_client.run( ).m_timer;
			const char*   map   = timer.map( );

			// a row of the board.
			const bool picks_run = command.ArgC( ) > 2 && argument_is( command, 1, "run" );

			if( picks_run && !pick_board_run( map, command.Arg( 2 ) ) )
				return;

			// pb, best, wr or run.
			char       refused[ 1024 ];
			const bool picks = command.ArgC( ) > 1;

			if( picks && !timer::compare_command( timer, command.Arg( 1 ), refused, sizeof( refused ) ) ) {
				console_print( "%s\n", refused );
				return;
			}

			// show what holds now.
			print_comparison( map );
		}

		// -- for the game tests --

		// p2sr_test_you <board row> [map]: until the next level start, the runner of that
		// row is "you", so a test has a board run of its own (tests/game/pb_board.cfg).
		void test_you_command( const sdk::CCommand& command ) {
			// the map given, else the one loaded.
			const char* given = command.Arg( 2 );
			const char* map   = given[ 0 ] ? given : g_client.run( ).m_timer.map( );

			// become that row's runner.
			std::int32_t row{ };
			const bool   found = parse_whole( command.Arg( 1 ), row ) && g_client.menus( ).m_boards.be_row( map, row );

			console_print( found ? "[p2sr] test you: %s on the board of %s\n"
			                     : "[p2sr] test you: no row %s on the board of %s yet\n",
			               command.Arg( 1 ), map[ 0 ] ? map : "no map" );
		}

		// p2sr_test_no_memory: no new savestate from now on, as on a computer without the memory for it
		// (tests/game/instant_restart.ps1).
		void test_no_memory_command( const sdk::CCommand& ) {
			savestates::test_without_memory( );
		}
	}

	void RunPart::add_commands( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		// for the player's binds and scripts.
		engine.add_word_command( "p2sr_restart",
		                         "Restart the level in challenge mode, workshop maps and Practice, and the whole run in a full "
		                         "game run. In Practice it goes back to the start without a load where it can; full always "
		                         "loads the level, and leaves a full game run alone",
		                         "full", &restart_command );

		engine.add_word_command( "p2sr_mode",
		                         "Print the mode and the run badge, or switch between run and practice mode",
		                         "run|practice", &mode_command );

		engine.add_word_command( "p2sr_takeover",
		                         "Practice: start a takeover, take the controls, or play up to the point again; with "
		                         "a word, list the run's points or pick one",
		                         "points|<n>", &takeover_command );

		engine.add_word_command( "p2sr_compare", "Show or pick what the timer's splits compare against",
		                         "pb|best|wr|run [board row]", &compare_command );

		if( !m_client->test_mode( ) )
			return;

		// for the game tests.
		engine.add_command( "p2sr_test_you",
		                    "Be the runner of a board row of this chamber (test mode only): p2sr_test_you <row> [map].",
		                    &test_you_command );
		engine.add_command( "p2sr_test_no_memory", "No memory for new savestates from now on (test mode only).",
		                    &test_no_memory_command );
	}
}
