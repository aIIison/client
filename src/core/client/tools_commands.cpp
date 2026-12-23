#include "tools_part.h"

#include "command_arguments.h"
#include "console.h"
#include "game_part.h"

#include <algorithm>
#include <cstddef>

namespace p2sr {

	namespace {
		// -- the practice tools: each says why when it can't act --

		void run_action( const char* action, const sdk::CCommand& command ) {
			g_client.tools( ).m_practice_tools.action( action, command.Arg( 1 ) );
		}

		void P2SR_CDECL save_command( const sdk::CCommand& command ) {
			run_action( "save_savestate", command );
		}

		void P2SR_CDECL load_command( const sdk::CCommand& command ) {
			run_action( "load_savestate", command );
		}

		void P2SR_CDECL mark_command( const sdk::CCommand& command ) {
			run_action( "save_bookmark", command );
		}

		void P2SR_CDECL goto_command( const sdk::CCommand& command ) {
			run_action( "load_bookmark", command );
		}

		void P2SR_CDECL timescale_command( const sdk::CCommand& command ) {
			run_action( "timescale", command );
		}

		void P2SR_CDECL retry_command( const sdk::CCommand& command ) {
			run_action( "restart_segment", command );
		}

		void P2SR_CDECL loop_command( const sdk::CCommand& command ) {
			if( argument_is( command, 1, "bookmarks" ) )
				run_action( "loop_bookmarks", command );
			else if( argument_is( command, 1, "splits" ) )
				run_action( "loop_splits", command );
			else
				console_print( "[p2sr] usage: p2sr_loop bookmarks|splits\n" );
		}

		void P2SR_CDECL segment_command( const sdk::CCommand& command ) {
			const auto arguments = arguments_of< 4 >( command );

			g_client.tools( ).m_practice_tools.segment( command.ArgC( ), arguments.data( ), &console_print_line,
			                                            nullptr );
		}

		// -- their old names, for the binds and cfgs that still have them --

		void P2SR_CDECL bookmark_command( const sdk::CCommand& command ) {
			const auto arguments = arguments_of< 3 >( command );

			g_client.tools( ).m_practice_tools.bookmark( command.ArgC( ), arguments.data( ), &console_print_line,
			                                             nullptr );
		}

		void P2SR_CDECL savestate_command( const sdk::CCommand& command ) {
			const auto arguments = arguments_of< 3 >( command );

			g_client.tools( ).m_practice_tools.savestate( command.ArgC( ), arguments.data( ), &console_print_line,
			                                              nullptr );
		}

		void P2SR_CDECL noclip_command( const sdk::CCommand& command ) {
			const auto arguments = arguments_of< 2 >( command );

			g_client.tools( ).m_practice_tools.noclip( command.ArgC( ), arguments.data( ), &console_print_line,
			                                           nullptr );
		}

		// one of the actions by its own name. Set slot serial still has no other command.
		void P2SR_CDECL practice_command( const sdk::CCommand& command ) {
			const char* action = command.Arg( 1 );

			if( !g_client.tools( ).m_practice_tools.action( action ) )
				console_print( "[p2sr] p2sr_practice: no action %s\n", action );
		}

		// -- viewsnaps and triggers --

		// the viewsnap binds (next, prev, reset, record, edit), and for the
		// game test status, arm <step> and divide <raw x> <raw y> [...].
		void P2SR_CDECL snap_command( const sdk::CCommand& command ) {
			ToolsPart& tools = g_client.tools( );

			// the route editor.
			if( argument_is( command, 1, "edit" ) ) {
				tools.open_viewsnap_editor( );
				return;
			}

			// the binds.
			if( tools.m_viewsnaps.action( command.Arg( 1 ) ) )
				return;

			// the tests' actions. the longest is divide: its name and the command's, then an x and a y for each read.
			constexpr std::size_t most_arguments = 2 + 2 * viewsnaps::most_divide_reads;

			const auto arguments = arguments_of< most_arguments >( command );
			const int  count     = std::min( command.ArgC( ), static_cast< int >( most_arguments ) );

			tools.m_viewsnaps.command( count, arguments.data( ), &console_print_line, nullptr );
		}

		// the trigger editor from the console, and for the game test (tests/game/trigger_editor.cfg).
		void P2SR_CDECL trigger_command( const sdk::CCommand& command ) {
			const auto arguments = arguments_of< 3 >( command );

			g_client.tools( ).m_trigger_tools.command( command.ArgC( ), arguments.data( ), &console_print_line,
			                                           nullptr );
		}
	}

	void ToolsPart::add_commands( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		// the practice tools.
		constexpr const char* slots{ "1|2|3|4|5|6|7|8|9" };

		engine.add_word_command( "p2sr_save", "Practice: save a savestate, to the slot in use without a number", slots,
		                         &save_command );

		engine.add_word_command( "p2sr_load", "Practice: load a savestate, from the slot in use without a number",
		                         slots, &load_command );

		engine.add_word_command( "p2sr_mark", "Practice: save a bookmark, to the slot in use without a number", slots,
		                         &mark_command );

		engine.add_word_command( "p2sr_goto", "Practice: go to a bookmark, the slot in use without a number", slots,
		                         &goto_command );

		engine.add_command( "p2sr_timescale",
		                    "Practice: the practice timescale on or off, or a speed: p2sr_timescale [0.1 to 10].",
		                    &timescale_command );

		engine.add_command( "p2sr_retry", "Practice: back to the start of the segment that loops.", &retry_command );

		engine.add_word_command( "p2sr_loop", "Practice: loop between bookmarks 1 and 2 or two splits, or stop",
		                         "bookmarks|splits", &loop_command );

		engine.add_word_command( "p2sr_segment", "Practice: loop a segment of your choice",
		                         "bookmarks <a> <b>|splits <name> <name>|again|stop", &segment_command );

		// viewsnaps. status, arm and divide are for tests.
		engine.add_word_command( "p2sr_snap", "Viewsnaps: arm a snap, reset the mouse, record or edit",
		                         "next|prev|reset|record|edit", &snap_command );

		// the trigger editor.
		engine.add_word_command( "p2sr_trigger", "Edit this map's split triggers",
		                         "edit|zone [name]|inputs|pick <n>|rename <name>|action <a>|rotate <deg>|list|save|"
		                         "done|view <0|1>",
		                         &trigger_command );

		// the names from before these were shortened (game_options/old_keys.h moves the binds).
		engine.add_old_command( "p2sr_bookmark", "Now p2sr_mark and p2sr_goto.", &bookmark_command );
		engine.add_old_command( "p2sr_savestate", "Now p2sr_save and p2sr_load.", &savestate_command );
		engine.add_old_command( "p2sr_noclip", "Now the game's own noclip.", &noclip_command );
		engine.add_old_command( "p2sr_practice", "Now a command for each action, such as p2sr_save.",
		                        &practice_command );
		engine.add_old_command( "p2sr_viewsnap", "Now p2sr_snap.", &snap_command );
	}
}
