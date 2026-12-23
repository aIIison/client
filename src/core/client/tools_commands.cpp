#include "tools_part.h"

#include "command_arguments.h"
#include "console.h"
#include "game_part.h"

#include <algorithm>
#include <cstddef>

namespace p2sr {

	namespace {
		// -- the practice tools: each says why when it can't act --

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

		void P2SR_CDECL timescale_command( const sdk::CCommand& command ) {
			const auto arguments = arguments_of< 2 >( command );

			g_client.tools( ).m_practice_tools.timescale( command.ArgC( ), arguments.data( ), &console_print_line,
			                                              nullptr );
		}

		void P2SR_CDECL segment_command( const sdk::CCommand& command ) {
			const auto arguments = arguments_of< 4 >( command );

			g_client.tools( ).m_practice_tools.segment( command.ArgC( ), arguments.data( ), &console_print_line,
			                                            nullptr );
		}

		// the practice actions the Keys & mouse page binds to keys, each with its slot from Settings and a toast.
		void P2SR_CDECL practice_command( const sdk::CCommand& command ) {
			const char* action = command.Arg( 1 );

			if( !g_client.tools( ).m_practice_tools.action( action ) )
				console_print( "[p2sr] p2sr_practice: no action %s\n", action );
		}

		// -- viewsnaps and triggers --

		// the viewsnap binds (next, prev, reset, record, edit), and for the
		// game test status, arm <step> and divide <raw x> <raw y> [...].
		void P2SR_CDECL viewsnap_command( const sdk::CCommand& command ) {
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
		engine.add_command( "p2sr_bookmark", "Practice: save or load a bookmark: p2sr_bookmark save|load [1-9].",
		                    &bookmark_command );

		engine.add_command( "p2sr_savestate", "Practice: save or load a savestate: p2sr_savestate save|load [1-9].",
		                    &savestate_command );

		engine.add_command( "p2sr_noclip", "Practice: noclip on or off: p2sr_noclip [0|1].", &noclip_command );

		engine.add_command( "p2sr_timescale", "Practice: the game's speed: p2sr_timescale <0.1 to 10>.",
		                    &timescale_command );

		engine.add_command(
		    "p2sr_segment",
		    "Practice: loop a segment: p2sr_segment bookmarks <a> <b> | splits <name> <name> | again | stop.",
		    &segment_command );

		engine.add_command( "p2sr_practice",
		                    "Practice: a bindable action: p2sr_practice "
		                    "save_bookmark|load_bookmark|save_savestate|load_savestate|noclip|timescale|"
		                    "restart_segment|loop_bookmarks|loop_splits|slot_serial.",
		                    &practice_command );

		engine.add_command(
		    "p2sr_viewsnap",
		    "Viewsnaps: a bindable action: p2sr_viewsnap next|prev|reset|record|edit; for tests: status, arm <step>, "
		    "divide <raw x> <raw y> [<raw x> <raw y> ...].",
		    &viewsnap_command );

		// the trigger editor.
		engine.add_command( "p2sr_trigger",
		                    "Edit this map's split triggers: p2sr_trigger edit|zone [name]|inputs|pick "
		                    "<n>|rename <name>|action <a>|rotate <deg>|list|save|done|view 0|1.",
		                    &trigger_command );
	}
}
