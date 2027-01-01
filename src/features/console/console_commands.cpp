#include "../../engine/console.h"
#include "bridge/engine_bridge.h"
#include "client.h"
#include "command_arguments.h"
#include "console.h"
#include "console_takeover.h"
#include "screen_input.h"
#include "shell.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

// p2sr_console: acts on the client's console through its own input, for development and the game tests.
namespace p2sr::console {
	namespace {
		// a key of the input line, by the name p2sr_console gives it.
		struct console_key_t {
			const char*  m_name;
			std::int32_t m_key;
			bool         m_control;
			bool         m_shift;
		};

		constexpr console_key_t console_keys[]{
		    { "up", ui_key::up, false, false },
		    { "down", ui_key::down, false, false },
		    { "tab", ui_key::tab, false, false },
		    { "shift_tab", ui_key::tab, false, true },
		    { "select_all", ui_key::a, true, false },
		};

		// Ctrl+V with this text, without leaving it on the player's clipboard.
		void paste_in_console( Console& console, const std::string& text ) {
			// keep what the clipboard holds.
			std::string kept;
			const bool  had_text = os::paste_text( kept );

			// paste the text.
			os::copy_text( text.c_str( ) );
			console.key( ui_key::v, true, false );
			console.frame( );

			// put it back. a clipboard without text before is left empty.
			os::copy_text( had_text ? kept.c_str( ) : "" );
		}

		// Ctrl+C or Ctrl+X, and prints what that put on the clipboard.
		void copy_from_console( Console& console, std::int32_t key ) {
			// keep what the clipboard holds.
			std::string kept;
			const bool  had_text = os::paste_text( kept );

			// copy or cut.
			console.key( key, true, false );
			console.frame( );

			// print it on one line.
			std::string copied;
			os::paste_text( copied );
			std::replace( copied.begin( ), copied.end( ), '\n', '|' );

			console_print( "[p2sr] console clipboard: %s\n", copied.c_str( ) );

			// put it back. a clipboard without text before is left empty.
			os::copy_text( had_text ? kept.c_str( ) : "" );
		}

		void act_on_console( Console& console, const sdk::CCommand& command ) {
			const std::string_view action = command.Arg( 1 );
			const std::string      text   = words_from( command, 2 );

			// open and close it.
			if( action == "open" && console.on( ) )
				console.open( );
			else if( action == "close" )
				console.close( );

			// type, and look through the output.
			else if( action == "type" )
				console.set_input( text.c_str( ) );
			else if( action == "submit" )
				console.submit( );
			else if( action == "filter" )
				console.set_filter( text.c_str( ) );

			// select output as a drag does, or part of the input line.
			else if( action == "select" && command.ArgC( ) == 6 )
				console.select_output( number_argument( command, 2 ), number_argument( command, 3 ), number_argument( command, 4 ),
				                       number_argument( command, 5 ) );
			else if( action == "select_input" && command.ArgC( ) == 4 )
				console.select_input( number_argument( command, 2 ), number_argument( command, 3 ) );

			// the clipboard.
			else if( action == "copy" )
				copy_from_console( console, ui_key::c );
			else if( action == "cut" )
				copy_from_console( console, ui_key::x );
			else if( action == "paste" )
				paste_in_console( console, text );

			// the other keys.
			for( const console_key_t& key : console_keys ) {
				if( action == key.m_name )
					console.key( key.m_key, key.m_control, key.m_shift );
			}
		}

		void print_console_state( const Console& console ) {
			EngineBridge&     engine      = g_client.game( );
			const ConsoleLog* log         = engine.console_log( );
			const std::size_t suggestions = console.suggestion_count( );

			const bool        hooked       = g_client.get< ConsoleTakeover >( ).hooked( );
			const char*       state        = console.showing( ) ? "open" : "closed";
			const char*       game_console = engine.console_visible( ) ? "visible" : "hidden";
			const char*       takeover     = hooked ? "hooked" : "not hooked";
			const char*       capture      = log ? "on" : "off";
			const std::size_t lines        = log ? log->count( ) : 0;

			// the first suggestion by name.
			std::string first;

			if( suggestions )
				first = std::string{ ", first " } + console.suggestions( )[ 0 ].m_name;

			console_print( "[p2sr] console: %s, game console %s, takeover %s, capture %s (%zu lines), %zu shown, %zu "
			               "suggestions%s, %zu history\n",
			               state, game_console, takeover, capture, lines, console.row_count( ), suggestions,
			               first.c_str( ), console.history_size( ) );
		}

		void print_console( const Console& console ) {
			print_console_state( console );

			// the three newest shown lines, oldest first; the state line isn't among them yet.
			const std::size_t newest = std::min< std::size_t >( console.row_count( ), 3 );

			for( std::size_t index = newest; index > 0; --index ) {
				const row_t& row = console.rows( )[ index - 1 ];
				console_print( "[p2sr] console line: %s%s\n", row.m_text, row.m_times );
			}

			// the input line, with its selection in brackets.
			std::size_t       start{ };
			std::size_t       end{ };
			const std::string input    = console.input( );
			const bool        selected = console.input_selection( start, end );

			const std::string before = input.substr( 0, start );
			const std::string inside = input.substr( start, end - start );
			const std::string after  = input.substr( end );

			console_print( "[p2sr] console input: %s%s%s%s%s\n", before.c_str( ), selected ? "[" : "", inside.c_str( ),
			               selected ? "]" : "", after.c_str( ) );
		}

		// p2sr_console [action]: acts on the client's console through its own input, then prints its
		// state (tests/game/console.cfg).
		void console_command( const sdk::CCommand& command ) {
			Console& console = g_client.get< Console >( );

			act_on_console( console, command );

			// the state as of the next frame's work, which runs a submitted line.
			console.frame( );
			print_console( console );
		}
	}

	void Console::first_frame( ) {
		game( ).add_word_command( "p2sr_console", "Show the client's console's state, or act on it",
		                          "open|close|type <text>|submit|filter <text>|select <row> <offset> <row> <offset>|"
		                          "select_input <from> <to>|up|down|tab|shift_tab|select_all|copy|cut|paste <text>",
		                          &console_command );
	}
}
