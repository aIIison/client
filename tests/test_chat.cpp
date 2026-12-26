#include "coop/chat.h"
#include "coop/chat_logic.h"
#include "chat_takeover.h"
#include "config.h"
#include "console/console_logic.h"
#include "events.h"
#include "frontend_interface.h"
#include "game_state.h"
#include "screen_input.h"
#include "tests.h"
#include "ui.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr::tests {
	namespace {
		using chat::Chat;
		using chat::chat_sources_t;
		using chat::clean_text;
		using chat::default_filter_flags;
		using chat::History;
		using chat::judge_line;
		using chat::line_context_t;
		using chat::make_row;
		using chat::Renames;
		using chat::row_t;
		using chat::say_line;
		using chat::selection_text;
		using chat::sender_t;
		using chat::split_sender;
		using chat::verdict_name;
		using chat::verdict_t;

		line_context_t context_with( const char* const* names, std::size_t count,
		                             std::int32_t flags = default_filter_flags ) noexcept {
			return { flags, names, count };
		}

		// a player's line shows unless its message is a SAR sync line;
		// a name change shows unless it names a name the client gave; the
		// game's filters still apply to the rest, join and leave never show.
		bool test_judge_line( ) {
			// one recorded partner name, and lines judged with and without it.
			const char*          partner[]{ "RunnerName" };
			const line_context_t none  = context_with( nullptr, 0 );
			const line_context_t named = context_with( partner, 1 );

			// a plain line shows; sar sync lines are hidden.
			if( judge_line( 1, 0, "Alice: hello", none ) != verdict_t::shown )
				return false;

			if( judge_line( 2, 0, "Bob: &^!$ 1 2 3", none ) != verdict_t::sar_sync )
				return false;

			if( judge_line( 2, 0, "Bob: &^?% synced", named ) != verdict_t::sar_sync )
				return false;

			// a real partner's chat always shows, even naming the client's name.
			if( judge_line( 2, 0, "Bob: RunnerName was fast", named ) != verdict_t::shown )
				return false;

			// renames to or from the client's name are hidden; others follow the filters.
			if( judge_line( 0, sdk::CHAT_FILTER_NAMECHANGE, "Player split changed name to RunnerName", named ) !=
			               verdict_t::client_rename )
				return false;

			if( judge_line( 0, sdk::CHAT_FILTER_NAMECHANGE, "Player RunnerName changed name to split", named ) !=
			               verdict_t::client_rename )
				return false;

			if( judge_line( 0, sdk::CHAT_FILTER_NAMECHANGE, "Player Bob changed name to Carol", named ) != verdict_t::shown )
				return false;

			if( judge_line( 0, sdk::CHAT_FILTER_NAMECHANGE, "Player Bob changed name to Carol",
			                       context_with( partner, 1, sdk::CHAT_FILTER_PUBLICCHAT ) ) != verdict_t::game_filter )
				return false;

			if( judge_line( 0, sdk::CHAT_FILTER_JOINLEAVE, "Player Bob left the game", none ) != verdict_t::game_filter )
				return false;

			if( judge_line( 0, sdk::CHAT_FILTER_TEAMCHANGE, "Player Bob joined team", none ) != verdict_t::game_filter )
				return false;

			if( judge_line( 0, sdk::CHAT_FILTER_SERVERMSG, "Server says hi", none ) != verdict_t::shown )
				return false;

			if( judge_line( 0, 0, "a plain line", none ) != verdict_t::shown )
				return false;

			if( std::strcmp( verdict_name( verdict_t::client_rename ), "client rename" ) != 0 )
				return false;

			return true;
		}

		bool test_clean_and_split( ) {
			// control characters go.
			char        out[ 16 ];
			std::size_t length = clean_text( "\x03"
			                                 "Bob\x01: hi\n",
			                                 out, sizeof( out ) );
			if( !( length == 7 && std::strcmp( out, "Bob: hi" ) == 0 ) )
				return false;

			// a character cut by the end goes whole: "abcdefghijklm" then a 3-byte character.
			length = clean_text( "abcdefghijklm\xE2\x82\xAC", out, sizeof( out ) );
			if( !( length == 13 && std::strcmp( out, "abcdefghijklm" ) == 0 ) )
				return false;

			if( !( clean_text( nullptr, out, sizeof( out ) ) == 0 && out[ 0 ] == '\0' ) )
				return false;

			// the sender is the part before the first colon.
			const sender_t alice  = split_sender( "Alice: hi: there" );
			if( !( alice.m_name_length == 5 && alice.m_message == 7 ) )
				return false;

			const sender_t spaced = split_sender( "Bob : salut" );
			if( !( spaced.m_name_length == 3 && spaced.m_message == 6 ) )
				return false;

			const sender_t none   = split_sender( "no colon here" );
			if( !( none.m_name_length == 0 && none.m_message == 0 ) )
				return false;

			return true;
		}

		bool test_say_line( ) {
			// quotes and line breaks can't leave the say argument; nothing to say makes no line.
			char line[ 64 ];
			if( !( say_line( "  hello \"world\"  ", false, line, sizeof( line ) ) &&
			          std::strcmp( line, "say \"hello 'world'\"" ) == 0 ) )
				return false;

			if( !( say_line( "go\nnow", true, line, sizeof( line ) ) &&
			     std::strcmp( line, "say_team \"gonow\"" ) == 0 ) )
				return false;

			if( !( !say_line( "   ", false, line, sizeof( line ) ) && line[ 0 ] == '\0' ) )
				return false;

			if( say_line( "hi", false, line, 4 ) )
				return false;

			// too long for out: cut, still one quoted argument.
			if( !( say_line( "abcdefghij", false, line, 12 ) && std::strcmp( line, "say \"abcde\"" ) == 0 ) )
				return false;

			return true;
		}

		bool test_renames( ) {
			// quotes and semicolons are dropped from a noted name, empty names ignored.
			Renames     renames;
			const char* names[ Renames::capacity ]{ };
			renames.note( "Run\"ner;", 10.0 );
			renames.note( nullptr, 10.0 );
			renames.note( "", 10.0 );

			// a name is kept for keep_seconds.
			if( !( renames.names( 10.0, names ) == 1 && std::strcmp( names[ 0 ], "Runner" ) == 0 ) )
				return false;

			if( renames.names( 10.0 + Renames::keep_seconds, names ) != 0 )
				return false;

			// the oldest drops out once the ring is full.
			for( int index = 0; index < 5; ++index ) {
				char name[ 8 ];
				name[ 0 ] = static_cast< char >( 'a' + index );
				name[ 1 ] = '\0';
				renames.note( name, 20.0 );
			}

			if( renames.names( 21.0, names ) != Renames::capacity )
				return false;

			for( const char* kept : names )
				if( std::strcmp( kept, "a" ) == 0 )
					return false;

			return true;
		}

		// split screen prints a line in each player's chat HUD: one line.
		bool test_history( ) {
			// the same line from the other split screen HUD right after is dropped.
			History history;
			int     first{ };
			int     second{ };
			if( !( history.add( "Alice: hi", 1, 1.0, &first ) && !history.add( "Alice: hi", 1, 1.1, &second ) &&
			          history.size( ) == 1 ) )
				return false;

			// the same HUD saying it again, or another HUD later, is a new line.
			if( !( history.add( "Alice: hi", 1, 1.2, &first ) && history.add( "Alice: hi", 1, 2.0, &second ) &&
			     history.size( ) == 3 ) )
				return false;

			if( !( !history.add( "", 1, 3.0, &first ) && history.at( 0 ).m_name_length == 5 &&
			     history.at( 0 ).m_message == 7 ) )
				return false;

			if( !( history.newest( ).m_sequence == 3 && history.find( 2 ) == &history.at( 1 ) && !history.find( 4 ) ) )
				return false;

			// the game's own lines have no sender.
			if( !( history.add( "Player Bob left: bye", 0, 4.0, &first ) && history.newest( ).m_name_length == 0 ) )
				return false;

			// a full history drops the oldest; clear empties it.
			for( int index = 0; index < static_cast< int >( History::capacity ); ++index )
				history.add( ( "line " + std::to_string( index ) ).c_str( ), 1, 10.0 + index, &first );

			if( !( history.size( ) == History::capacity && !history.find( 4 ) &&
			     std::strcmp( history.newest( ).m_text, "line 63" ) == 0 ) )
				return false;

			history.clear( );

			return history.size( ) == 0;
		}

		// rows split around the selection, the name apart; copying joins the
		// selected parts with line breaks.
		bool test_rows_and_copy( ) {
			// two lines, selected from inside the first name to the end of the second.
			History history;
			history.add( "Alice: hello there", 1, 0.0, nullptr );
			history.add( "Bob: hi", 2, 0.1, nullptr );
			console::OutputSelection selection;
			selection.start( { 1, 2 } );
			selection.extend( { 2, 3 } );
			row_t row{ };

			// each row marks its selected parts.
			make_row( history.at( 0 ), selection, row );
			if( !( std::strcmp( row.m_name_before, "Al" ) == 0 && std::strcmp( row.m_name_marked, "ice" ) == 0 &&
			          row.m_name_after[ 0 ] == '\0' && row.m_before[ 0 ] == '\0' &&
			          std::strcmp( row.m_marked, ": hello there" ) == 0 && row.m_after[ 0 ] == '\0' &&
			          row.m_player == 1 && row.m_line == 1 ) )
				return false;

			make_row( history.at( 1 ), selection, row );
			if( !( std::strcmp( row.m_name_marked, "Bob" ) == 0 && row.m_marked[ 0 ] == '\0' &&
			     std::strcmp( row.m_after, ": hi" ) == 0 ) )
				return false;

			// copying takes only the marked text.
			std::size_t lines{ };
			if( !( selection_text( history, selection, lines ) == "ice: hello there\nBob" && lines == 2 ) )
				return false;

			selection.select_all( );
			if( !( selection_text( history, selection, lines ) == "Alice: hello there\nBob: hi" && lines == 2 ) )
				return false;

			make_row( history.at( 1 ), console::OutputSelection{ }, row );

			return std::strcmp( row.m_name_before, "Bob" ) == 0 && std::strcmp( row.m_before, ": hi" ) == 0 &&
			       row.m_marked[ 0 ] == '\0';
		}

		// the line editor the chat box shares with the console: select,
		// copy, cut, paste and the word jumps.
		bool test_line_editor( ) {
			// word jumps move the caret, and select with shift.
			console::LineEditor editor;
			editor.set( "hello big world" );
			editor.word_left( );
			if( editor.caret( ) != 10 )
				return false;

			if( !( editor.word_left( true ) && editor.selection( ) == "big " ) )
				return false;

			if( !( editor.word_left( true ) && editor.selection( ) == "hello big " && editor.word_left( ) &&
			     !editor.word_left( ) ) )
				return false;

			if( !( editor.word_right( ) && editor.caret( ) == 6 && editor.word_right( true ) &&
			     editor.selection( ) == "big " ) )
				return false;

			editor.end( );
			if( editor.word_right( ) )
				return false;

			// Ctrl+A, Ctrl+X, then Ctrl+V twice: the cut text back, then again.
			editor.select_all( );
			const std::string cut = editor.selection( );

			if( !( cut == "hello big world" && editor.erase_selection( ) && editor.length( ) == 0 ) )
				return false;

			editor.insert( console::paste_line( cut.c_str( ), " " ).c_str( ) );
			editor.insert( console::paste_line( " again", " " ).c_str( ) );

			// several lines join with spaces into one chat line.
			editor.insert( console::paste_line( "\nand\r\nmore \n", " " ).c_str( ) );
			return std::strcmp( editor.text( ), "hello big world againand more" ) == 0;
		}

		struct fake_game_t {
			double      m_now{ };
			std::string m_ran;
			bool        m_hud{ true };
		};

		chat_sources_t fake_sources( Ui& ui, Events& events, Config& config, fake_game_t& game ) {
			chat_sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_events  = &events;
			sources.m_config  = &config;
			sources.m_context = &game;
			sources.m_run     = []( void* context, const char* line ) {
                static_cast< fake_game_t* >( context )->m_ran += std::string{ line } + ";";
			};

			sources.m_hud   = []( void* context ) { return static_cast< fake_game_t* >( context )->m_hud; };
			sources.m_clock = []( void* context ) { return static_cast< fake_game_t* >( context )->m_now; };

			return sources;
		}

		// a chat with a fake game behind it, and what the checks on its feed share.
		struct feed_test_t {
			Ui          m_ui;
			Events      m_events;
			Config      m_config;
			fake_game_t m_game;
			Chat        m_chat;
			int         m_hud{ };
		};

		// a frame after a moment the feed changes at, so the checks never
		// hang on how the last bit of a sum such as 12.0 + 0.2 rounds.
		constexpr double past = 0.001;

		// passes the check through, naming its line in the log when it failed.
		bool holds( bool passed, int line ) {
			if( !passed )
				std::printf( "    chat feed: the check at line %d failed\n", line );

			return passed;
		}

		bool feed_installs( feed_test_t& test ) {
			Config& config = test.m_config;
			Chat&   chat   = test.m_chat;

			// installing listens to frames and adds the line time setting.
			return holds( chat.install( fake_sources( test.m_ui, test.m_events, config, test.m_game ) ) &&
			                  test.m_events.listener_count( event_t::frame ) == 1 &&
			                  config.find( Chat::line_seconds_setting ) != invalid_setting &&
			                  config.integer( config.find( Chat::line_seconds_setting ) ) == Chat::default_line_seconds,
			              __LINE__ );
		}

		bool feed_keeps_renames_out( feed_test_t& test ) {
			Chat& chat = test.m_chat;

			// a rename to a recorded partner's name is kept out.
			chat.client_renamed( "Runner" );

			if( !holds( chat.receive( 0, sdk::CHAT_FILTER_NAMECHANGE, "Player split changed name to Runner", &test.m_hud ) &&
			                chat.history( ).size( ) == 0,
			            __LINE__ ) )
				return false;

			// it is counted and remembered.
			if( !holds( chat.judged( verdict_t::client_rename ) == 1 &&
			                std::strcmp( chat.last_kept_out( verdict_t::client_rename ),
			                             "Player split changed name to Runner" ) == 0,
			            __LINE__ ) )
				return false;

			// so is the rename back.
			chat.client_renamed( nullptr );

			return holds( chat.receive( 0, sdk::CHAT_FILTER_NAMECHANGE, "Player Runner changed name to split", &test.m_hud ) &&
			                  chat.judged( verdict_t::client_rename ) == 2,
			              __LINE__ );
		}

		bool feed_lines_fade( feed_test_t& test ) {
			Chat&        chat = test.m_chat;
			fake_game_t& game = test.m_game;

			// two chat lines come into the feed.
			if( !holds( chat.receive( 1, 0,
			                          "\x03"
			                          "Alice\x01: hello",
			                          &test.m_hud ) &&
			                chat.receive( 2, 0, "Bob: hi", &test.m_hud ),
			            __LINE__ ) )
				return false;

			chat.frame( );

			if( !holds( chat.feed_count( ) == 2 && !chat.feed_rows( )[ 0 ].m_faded &&
			                std::strcmp( chat.feed_rows( )[ 0 ].m_name_before, "Alice" ) == 0,
			            __LINE__ ) )
				return false;

			// they stay until their time.
			game.m_now = 11.9;
			chat.frame( );

			if( !holds( chat.feed_count( ) == 2 && !chat.feed_rows( )[ 1 ].m_faded, __LINE__ ) )
				return false;

			// then fade.
			game.m_now = 12.0 + past;
			chat.frame( );

			if( !holds( chat.feed_count( ) == 2 && chat.feed_rows( )[ 0 ].m_faded && chat.feed_rows( )[ 1 ].m_faded,
			            __LINE__ ) )
				return false;

			// then leave the feed, and stay in the history.
			game.m_now = 12.0 + Chat::fade_seconds + past;
			chat.frame( );

			return holds( chat.feed_count( ) == 0 && chat.history( ).size( ) == 2, __LINE__ );
		}

		bool feed_shows_only_so_many( feed_test_t& test ) {
			Chat&        chat = test.m_chat;
			fake_game_t& game = test.m_game;

			// more than feed_shown lines: the oldest fade at once.
			for( std::size_t index = 0; index <= Chat::feed_shown; ++index )
				chat.receive( 1, 0, ( "Alice: " + std::to_string( index ) ).c_str( ), &test.m_hud );

			chat.frame( );

			if( !holds( chat.feed_count( ) == Chat::feed_shown + 1 && chat.feed_rows( )[ 0 ].m_faded &&
			                !chat.feed_rows( )[ 1 ].m_faded,
			            __LINE__ ) )
				return false;

			// after their time and the fade, the feed is empty.
			game.m_now += Chat::default_line_seconds + past;
			chat.frame( );
			game.m_now += Chat::fade_seconds + past;
			chat.frame( );

			return holds( chat.feed_count( ) == 0, __LINE__ );
		}

		bool feed_starts_over_when_full( feed_test_t& test ) {
			Chat& chat = test.m_chat;

			// fill every row of the feed.
			for( std::size_t index = 0; index < Chat::feed_capacity; ++index )
				chat.receive( 2, 0, ( "Bob: " + std::to_string( index ) ).c_str( ), &test.m_hud );

			chat.frame( );

			if( !holds( chat.feed_count( ) == Chat::feed_capacity &&
			                !chat.feed_rows( )[ Chat::feed_capacity - 1 ].m_faded,
			            __LINE__ ) )
				return false;

			// one more line has to wait while every row fades.
			chat.receive( 2, 0, "Bob: waiting", &test.m_hud );
			chat.frame( );

			if( !holds( chat.feed_count( ) == Chat::feed_capacity &&
			                chat.feed_rows( )[ Chat::feed_capacity - 1 ].m_faded,
			            __LINE__ ) )
				return false;

			// then the feed starts over with the waiting line.
			test.m_game.m_now += Chat::fade_seconds + past;
			chat.frame( );

			return holds( chat.feed_count( ) == 1 && std::strcmp( chat.feed_rows( )[ 0 ].m_text, "Bob: waiting" ) == 0,
			              __LINE__ );
		}

		bool feed_leaves_a_hidden_hud( feed_test_t& test ) {
			Chat& chat = test.m_chat;

			// with the HUD off the game's chat has the line.
			test.m_game.m_hud = false;

			if( !holds( !chat.receive( 1, 0, "Alice: lost?", &test.m_hud ) && !chat.open( false ), __LINE__ ) )
				return false;

			chat.frame( );

			return holds( chat.feed_count( ) == 0, __LINE__ );
		}

		// lines the chat takes come into the feed, fade after their time and
		// go once every one has faded; a recorded partner's rename never
		// shows; off, or with the HUD off, the game's own chat has them.
		bool test_feed( ) {
			feed_test_t test;

			// each step goes on from where the one before left the feed.
			if( !feed_installs( test ) || !feed_keeps_renames_out( test ) || !feed_lines_fade( test ) )
				return false;

			if( !feed_shows_only_so_many( test ) || !feed_starts_over_when_full( test ) ||
			    !feed_leaves_a_hidden_hud( test ) )
				return false;

			// removing stops listening.
			test.m_chat.remove( );

			return holds( test.m_events.listener_count( event_t::frame ) == 0, __LINE__ );
		}

		// the box's keys: Shift selects, Ctrl+X cuts, Ctrl+A selects all,
		// Ctrl+Left and Right go by words, typing replaces the selection;
		// Enter queues the say line and closes.
		bool test_box_keys( ) {
			// a chat box with three words typed.
			Ui          ui;
			Events      events;
			Config      config;
			fake_game_t game;
			Chat        chat;
			bool        passed = chat.install( fake_sources( ui, events, config, game ) );
			std::size_t start{ };
			std::size_t end{ };

			chat.set_input( "hello big world" );

			// select the last word, cut it, then select all and type over it.
			chat.key( ui_key::left, true, true );
			passed = passed && chat.input_selection( start, end ) && start == 10 && end == 15;
			chat.key( ui_key::x, true, false );
			passed = passed && chat.input( ) == "hello big " && !chat.input_selection( start, end );
			chat.key( ui_key::a, true, false );
			passed = passed && chat.input_selection( start, end ) && start == 0 && end == 10;
			chat.text( "gg" );
			passed = passed && chat.input( ) == "gg" && !chat.input_selection( start, end );
			chat.select_input( 0, 1 );
			passed = passed && chat.input_selection( start, end ) && start == 0 && end == 1;
			chat.key( ui_key::home, false, false );
			passed = passed && !chat.input_selection( start, end );

			// enter sends and empties the box.
			chat.submit( );
			passed = passed && chat.input( ).empty( );
			chat.remove( );

			return passed;
		}

		// the takeover hooks only once the client module is there; never in a test.
		bool test_takeover( ) {
			Events                  events;
			ChatTakeover            takeover;
			ChatTakeover::sources_t sources{ };
			sources.m_events = &events;
			sources.m_line   = []( void*, std::int32_t, std::int32_t, const char*, const void* ) { return true; };
			sources.m_open   = []( void*, bool ) { return true; };

			// missing callbacks are refused; a whole set installs.
			const bool   refused   = !takeover.install( { &events, nullptr, nullptr, nullptr, nullptr } );
			const bool   installed = takeover.install( sources ) && events.listener_count( event_t::frame ) == 1;
			game_state_t state{ };

			// with no client module it keeps waiting, and remove stops it.
			for( std::uint32_t frame = 0; frame <= frontend::find_interval_frames; ++frame )
				events.dispatch( frame_event_t{ frame, 0.0f, &state } );

			const bool waiting = !takeover.hooked( ) && events.listener_count( event_t::frame ) == 1;

			takeover.remove( );
			return refused && installed && waiting && events.listener_count( event_t::frame ) == 0;
		}

		const test_t tests[]{
		    { "chat judges lines", &test_judge_line },
		    { "chat cleans and splits lines", &test_clean_and_split },
		    { "chat say line", &test_say_line },
		    { "chat client renames", &test_renames },
		    { "chat history", &test_history },
		    { "chat rows and copy", &test_rows_and_copy },
		    { "chat line editor", &test_line_editor },
		    { "chat feed", &test_feed },
		    { "chat box keys", &test_box_keys },
		    { "chat takeover waits for the client", &test_takeover },
		};
	}

	test_table_t chat_tests( ) noexcept {
		return make_table( tests );
	}
}
