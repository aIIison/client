#include "chat.h"

#include "bridge/engine_bridge.h"
#include "chat_takeover.h"
#include "client.h"
#include "client/command_arguments.h"
#include "console.h"
#include "screen_input.h"
#include "shell.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

// p2sr_chat: acts on the client's chat through its own input, for development and the game tests.
namespace p2sr::chat {
	namespace {
		// presses Ctrl with the key, and gives the clipboard back the text it held before.
		void press_clipboard_key( Chat& chat, std::int32_t key ) {
			std::string kept;
			const bool  had_text = os::paste_text( kept );

			chat.key( key, true, false );
			chat.frame( );

			// what reached the clipboard, on one line.
			std::string clipboard;
			os::paste_text( clipboard );
			std::replace( clipboard.begin( ), clipboard.end( ), '\n', '|' );

			console_print( "[p2sr] chat clipboard: %s\n", clipboard.c_str( ) );
			os::copy_text( had_text ? kept.c_str( ) : "" );
		}

		void paste_into_chat( Chat& chat, const std::string& text ) {
			std::string kept;
			const bool  had_text = os::paste_text( kept );

			// paste the text.
			os::copy_text( text.c_str( ) );
			chat.key( ui_key::v, true, false );
			chat.frame( );

			// the player's own text goes back.
			os::copy_text( had_text ? kept.c_str( ) : "" );
		}

		// the box, the text in it and what is sent. false for any other action.
		bool act_on_chat_box( Chat& chat, const sdk::CCommand& command ) {
			// what follows the action.
			const std::string text = words_from( command, 2 );

			if( argument_is( command, 1, "open" ) )
				chat.open( false );
			else if( argument_is( command, 1, "open_team" ) )
				chat.open( true );
			else if( argument_is( command, 1, "close" ) )
				chat.close( );
			else if( argument_is( command, 1, "submit" ) )
				chat.submit( );
			else if( argument_is( command, 1, "type" ) )
				chat.set_input( text.c_str( ) );
			else if( argument_is( command, 1, "key" ) ) {
				chat.key( 0, false, false );
				chat.text( text.c_str( ) );
			}
			else
				return false;

			return true;
		}

		// what is selected, and the clipboard.
		void act_on_chat_selection( Chat& chat, const sdk::CCommand& command ) {
			// select <row> <offset> <row> <offset>, in the kept lines.
			if( argument_is( command, 1, "select" ) && command.ArgC( ) == 6 )
				chat.select_history( number_argument( command, 2 ), number_argument( command, 3 ),
				                     number_argument( command, 4 ), number_argument( command, 5 ) );

			// select_input <from> <to>, in the box.
			if( argument_is( command, 1, "select_input" ) && command.ArgC( ) == 4 )
				chat.select_input( number_argument( command, 2 ), number_argument( command, 3 ) );

			if( argument_is( command, 1, "select_all" ) )
				chat.key( ui_key::a, true, false );

			// the clipboard.
			if( argument_is( command, 1, "copy" ) )
				press_clipboard_key( chat, ui_key::c );

			if( argument_is( command, 1, "cut" ) )
				press_clipboard_key( chat, ui_key::x );

			if( argument_is( command, 1, "paste" ) )
				paste_into_chat( chat, words_from( command, 2 ) );
		}

		unsigned long long judged( const Chat& chat, verdict_t verdict ) {
			return static_cast< unsigned long long >( chat.judged( verdict ) );
		}

		void print_chat_state( const Chat& chat ) {
			// the state, then what became of every line so far.
			const ChatTakeover& takeover = g_client.get< ChatTakeover >( );
			const char*         box      = chat.showing( ) ? "open" : "closed";
			const char*         team     = chat.showing( ) && chat.team( ) ? " (team)" : "";
			const char*         hooked   = takeover.hooked( ) ? "hooked" : "not hooked";

			console_print( "[p2sr] chat: box %s%s, takeover %s, %zu kept, %zu in the feed, %llu shown, %llu by the "
			               "game's filters, %llu client renames, %llu SAR sync, %llu to the game's feed\n",
			               box, team, hooked, chat.history( ).size( ), chat.feed_count( ),
			               judged( chat, verdict_t::shown ), judged( chat, verdict_t::game_filter ),
			               judged( chat, verdict_t::client_rename ), judged( chat, verdict_t::sar_sync ),
			               static_cast< unsigned long long >( takeover.stock_lines( ) ) );

			console_print( "[p2sr] the game's own chat box: %s\n", takeover.game_box_open( ) ? "open" : "closed" );
		}

		void print_chat_lines( const Chat& chat ) {
			// the three newest kept lines, oldest first, with who sent them.
			const History& history = chat.history( );
			const std::size_t    first   = history.size( ) > 3 ? history.size( ) - 3 : 0;

			for( std::size_t index = first; index < history.size( ); ++index )
				console_print( "[p2sr] chat line: player %d: %s\n", history.at( index ).m_player,
				               history.at( index ).m_text );

			// the newest line each reason kept out.
			for( const verdict_t verdict :
			     { verdict_t::game_filter, verdict_t::client_rename, verdict_t::sar_sync } ) {
				const char* line = chat.last_kept_out( verdict );

				if( line[ 0 ] )
					console_print( "[p2sr] chat kept out (%s): %s\n", verdict_name( verdict ), line );
			}

			// what the player sent.
			for( const std::string& line : chat.sent( ) )
				console_print( "[p2sr] chat sent: %s\n", line.c_str( ) );
		}

		// the text in the box, with the selection in [ ].
		void print_chat_input( const Chat& chat ) {
			std::size_t start{ };
			std::size_t end{ };
			const bool  selected = chat.input_selection( start, end );

			// the text before, in and after the selection.
			const std::string input  = chat.input( );
			const std::string before = input.substr( 0, start );
			const std::string inside = input.substr( start, end - start );
			const std::string after  = input.substr( end );

			console_print( "[p2sr] chat input: %s%s%s%s%s\n", before.c_str( ), selected ? "[" : "", inside.c_str( ),
			               selected ? "]" : "", after.c_str( ) );
		}

		// p2sr_chat [action]: the action, then the chat's state (tests/game/chat.cfg). open and
		// open_team act as the say and say_team binds do, type puts the text in the box, key types
		// it at the caret, and submit is Enter.
		void chat_command( const sdk::CCommand& command ) {
			Chat& chat = g_client.get< Chat >( );

			if( !act_on_chat_box( chat, command ) )
				act_on_chat_selection( chat, command );

			// the box takes it in at its next frame.
			chat.frame( );

			print_chat_state( chat );
			print_chat_lines( chat );
			print_chat_input( chat );
		}
	}

	void Chat::first_frame( ) {
		game( ).add_word_command( "p2sr_chat", "Show the client's chat's state, or act on it",
		                          "open|open_team|close|type <text>|key <text>|submit|select <row> <offset> <row> "
		                          "<offset>|select_input <from> <to>|select_all|copy|cut|paste <text>",
		                          &chat_command );
	}
}
