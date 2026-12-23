#include "tools_part.h"

#include "boards/playback.h"
#include "command_arguments.h"
#include "console.h"
#include "demos/engine_demo_recorder.h"
#include "game_options/game_options_screen.h"
#include "game_part.h"
#include "mod_loader.h"

#include <algorithm>
#include <cstring>

namespace p2sr {

	namespace {
		void P2SR_CDECL timescale_command( const sdk::CCommand& command ) {
			g_client.tools( ).m_practice_tools.timescale( command.ArgC( ), arguments_of< 2 >( command ).data( ),
			                                              &console_print_line, nullptr );
		}

		// p2sr_viewsnap: the viewsnap binds (next, prev, reset, record, edit), and for the
		// game test status, arm <step> and divide <raw x> <raw y> [...].
		void P2SR_CDECL viewsnap_command( const sdk::CCommand& command ) {
			if( std::strcmp( command.Arg( 1 ), "edit" ) == 0 )
				g_client.tools( ).open_viewsnap_editor( );
			else if( !g_client.tools( ).m_viewsnaps.action( command.Arg( 1 ) ) )
				g_client.tools( ).m_viewsnaps.command(
				    std::min( command.ArgC( ), 2 + 2 * static_cast< int >( viewsnaps::most_divide_reads ) ),
				    arguments_of< 2 + 2 * viewsnaps::most_divide_reads >( command ).data( ), &console_print_line,
				    nullptr );
		}

		// p2sr_trigger: the trigger editor from the console, and the game test (tests/game/trigger_editor.cfg).
		void P2SR_CDECL trigger_command( const sdk::CCommand& command ) {
			g_client.tools( ).m_trigger_tools.command( command.ArgC( ), arguments_of< 3 >( command ).data( ),
			                                           &console_print_line, nullptr );
		}
	}

	void ToolsPart::add_commands( ) {
		EngineBridge& engine = m_client->game( ).m_engine;

		// the practice tools' commands (3.6); each says why when it can't act.
		engine.add_command( "p2sr_bookmark", "Practice: save or load a bookmark: p2sr_bookmark save|load [1-9].",
		                    []( const sdk::CCommand& command ) {
			                    g_client.tools( ).m_practice_tools.bookmark( command.ArgC( ),
			                                                                 arguments_of< 3 >( command ).data( ),
			                                                                 &console_print_line, nullptr );
		                    } );

		engine.add_command( "p2sr_savestate", "Practice: save or load a savestate: p2sr_savestate save|load [1-9].",
		                    []( const sdk::CCommand& command ) {
			                    g_client.tools( ).m_practice_tools.savestate( command.ArgC( ),
			                                                                  arguments_of< 3 >( command ).data( ),
			                                                                  &console_print_line, nullptr );
		                    } );

		engine.add_command(
		    "p2sr_noclip", "Practice: noclip on or off: p2sr_noclip [0|1].", []( const sdk::CCommand& command ) {
			    g_client.tools( ).m_practice_tools.noclip( command.ArgC( ), arguments_of< 2 >( command ).data( ),
			                                               &console_print_line, nullptr );
		    } );

		engine.add_command( "p2sr_timescale", "Practice: the game's speed: p2sr_timescale <0.1 to 10>.",
		                    &timescale_command );

		engine.add_command(
		    "p2sr_segment",
		    "Practice: loop a segment: p2sr_segment bookmarks <a> <b> | splits <name> <name> | again | stop.",
		    []( const sdk::CCommand& command ) {
			    g_client.tools( ).m_practice_tools.segment( command.ArgC( ), arguments_of< 4 >( command ).data( ),
			                                                &console_print_line, nullptr );
		    } );

		// p2sr_practice: the practice actions the Controls page binds to keys,
		// each with its slot from Settings and a toast.
		engine.add_command( "p2sr_practice",
		                    "Practice: a bindable action: p2sr_practice "
		                    "save_bookmark|load_bookmark|save_savestate|load_savestate|noclip|timescale|"
		                    "restart_segment|loop_bookmarks|loop_splits|slot_serial.",
		                    []( const sdk::CCommand& command ) {
			                    if( !g_client.tools( ).m_practice_tools.action( command.Arg( 1 ) ) )
				                    console_print( "[p2sr] p2sr_practice: no action %s\n", command.Arg( 1 ) );
		                    } );

		engine.add_command(
		    "p2sr_viewsnap",
		    "Viewsnaps: a bindable action: p2sr_viewsnap next|prev|reset|record|edit; for tests: status, arm <step>, "
		    "divide <raw x> <raw y> [<raw x> <raw y> ...].",
		    &viewsnap_command );

		engine.add_command( "p2sr_trigger",
		                    "Edit this map's split triggers: p2sr_trigger edit|zone [name]|inputs|pick "
		                    "<n>|rename <name>|action <a>|rotate <deg>|list|save|done|view 0|1.",
		                    &trigger_command );
	}
}
