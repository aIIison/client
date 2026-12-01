#include "config.h"
#include "console/console.h"
#include "console/console_logic.h"
#include "console_log.h"
#include "console_takeover.h"
#include "events.h"
#include "files.h"
#include "game_state.h"
#include "screen_input.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace p2sr::tests {
	namespace {
		// the lines from the newest back, joined with '|'.
		std::string newest_lines( const ConsoleLog& log ) {
			std::string out;
			log.visit(
			    []( void* context, const console_line_t& line ) {
				    auto& text = *static_cast< std::string* >( context );
				    text += std::string{ line.m_text, line.m_length } + "|";
				    return true;
			    },
			    &out );
			return out;
		}

		// prints end lines at '\n', an open line takes the next print, control
		// characters go, and the oldest lines drop out of the fixed ring.
		bool test_log_lines( ) {
			ConsoleLog log;
			log.append( console_kind_t::normal, 0, "first\nsec" );
			log.append( console_kind_t::normal, 0, "ond\r\n\n" );
			log.append( console_kind_t::colored, 0xFF8000, "orange\tline\x01\n" );
			bool ok = log.count( ) == 4 && newest_lines( log ) == "orange\tline||second|first|";

			// the open line keeps the colour it started with.
			const std::uint64_t revision = log.revision( );
			log.append( console_kind_t::developer, 0, "dev " );
			log.append( console_kind_t::colored, 0x00FF00, "still dev\n" );
			const console_line_t* newest{ };
			log.visit(
			    []( void* context, const console_line_t& line ) {
				    *static_cast< const console_line_t** >( context ) = &line;
				    return false;
			    },
			    &newest );
			ok = ok && log.revision( ) > revision && newest && newest->m_kind == console_kind_t::developer && text_is( newest->m_text, "dev still dev" );

			for( std::size_t line = 0; line < ConsoleLog::line_capacity + 10; ++line ) {
				char text[ 32 ];
				std::snprintf( text, sizeof( text ), "line %zu\n", line );
				log.append( console_kind_t::normal, 0, text );
			}
			std::string oldest;
			log.visit(
			    []( void* context, const console_line_t& line ) {
				    *static_cast< std::string* >( context ) = line.m_text;
				    return true;
			    },
			    &oldest );
			ok = ok && log.count( ) == ConsoleLog::line_capacity && oldest == "line 10";

			log.clear( );
			return ok && log.count( ) == 0 && newest_lines( log ).empty( );
		}

		// a line longer than a slot goes on in the next one, a UTF-8
		// character never cut in two.
		bool test_log_long_lines( ) {
			ConsoleLog  log;
			std::string text( console_line_t::text_capacity - 2, 'a' );
			text += "\xC3\xA9z\n";  // é lands across the slot's end
			log.append( console_kind_t::colored, 0x123456, text.c_str( ) );

			struct seen_t {
				std::string m_lines[ 2 ];
				bool        m_continued[ 2 ]{ };
				std::size_t m_count{ };
			} seen;
			log.visit(
			    []( void* context, const console_line_t& line ) {
				    auto& seen = *static_cast< seen_t* >( context );
				    if( seen.m_count < 2 ) {
					    seen.m_lines[ seen.m_count ]     = std::string{ line.m_text, line.m_length };
					    seen.m_continued[ seen.m_count ] = line.m_continued && line.m_kind == console_kind_t::colored && line.m_color == 0x123456;
				    }
				    ++seen.m_count;
				    return true;
			    },
			    &seen );
			return seen.m_count == 2 && seen.m_lines[ 0 ] == "\xC3\xA9z" && seen.m_continued[ 0 ] && !seen.m_continued[ 1 ] &&
			       seen.m_lines[ 1 ] == std::string( console_line_t::text_capacity - 2, 'a' );
		}

		bool test_line_editor( ) {
			console::LineEditor editor;
			bool                ok = editor.insert( "sv_cheats" ) && editor.caret( ) == 9;
			ok                     = ok && editor.home( ) && !editor.left( ) && editor.insert( "]" ) && text_is( editor.text( ), "]sv_cheats" );
			ok                     = ok && editor.end( ) && editor.insert( " 1" ) && editor.backspace( ) && text_is( editor.text( ), "]sv_cheats " );
			ok                     = ok && editor.home( ) && editor.erase( ) && text_is( editor.text( ), "sv_cheats " ) && editor.caret( ) == 0;

			// whole UTF-8 characters, no control characters.
			editor.set( "a\xC3\xA9" );
			ok = ok && editor.length( ) == 3 && editor.left( ) && editor.caret( ) == 1 && editor.backspace( ) && text_is( editor.text( ), "\xC3\xA9" );
			ok = ok && !editor.insert( "\x01\n" ) && !editor.insert( "\xC3" ) && editor.right( ) && editor.caret( ) == 2;

			// full: what doesn't fit is left out.
			editor.set( std::string( console::LineEditor::capacity + 20, 'x' ).c_str( ) );
			ok = ok && editor.length( ) == console::LineEditor::capacity - 1 && !editor.insert( "y" );
			editor.clear( );
			return ok && editor.length( ) == 0 && editor.caret( ) == 0;
		}

		// clipboard text becomes one line: one line keeps its spacing, several
		// are trimmed and joined as separate commands, blank ones dropped.
		bool test_paste_line( ) {
			bool ok = console::paste_line( nullptr ).empty( ) && console::paste_line( "" ).empty( ) && console::paste_line( "\r\n\n  \t\n" ).empty( );
			ok      = ok && console::paste_line( " sv_cheats 1 " ) == " sv_cheats 1 " && console::paste_line( "noclip\r\n" ) == "noclip";
			ok      = ok && console::paste_line( "\n\nbind\tf \"+jump\"\n" ) == "bind f \"+jump\"";
			ok      = ok && console::paste_line( "sv_cheats 1\r\n\r\n  noclip  \n\tgod\n" ) == "sv_cheats 1; noclip; god";
			const std::string controls{ 'a', '\x01', 'b', '\x7F', 'c' };
			ok = ok && console::paste_line( controls.c_str( ) ) == "abc" && console::paste_line( "\xC3\xA9t\xC3\xA9" ) == "\xC3\xA9t\xC3\xA9";

			// what goes into a full line is cut there, in whole characters.
			console::LineEditor editor;
			editor.set( "echo " );
			ok = ok && editor.insert( console::paste_line( "one\ntwo" ).c_str( ) ) && text_is( editor.text( ), "echo one; two" );
			editor.set( std::string( console::LineEditor::capacity - 2, 'x' ).c_str( ) );
			return ok && !editor.insert( console::paste_line( "\xC3\xA9" ).c_str( ) ) && editor.length( ) == console::LineEditor::capacity - 2;
		}

		bool test_history( ) {
			console::History history;
			history.add( "map sp_a1_intro1" );
			history.add( "  " );
			history.add( "sv_cheats 1" );
			history.add( "sv_cheats 1" );
			history.add( " noclip " );
			bool ok = history.size( ) == 3 && history.at( 2 ) == "noclip";

			// back from the newest, and forward past it to the draft.
			ok = ok && text_is( history.older( ), "noclip" ) && text_is( history.older( ), "sv_cheats 1" ) && text_is( history.older( ), "map sp_a1_intro1" ) &&
			     !history.older( ) && history.browsing( );
			ok = ok && text_is( history.newer( ), "sv_cheats 1" ) && text_is( history.newer( ), "noclip" ) && !history.newer( ) && !history.browsing( ) && !history.newer( );

			console::History loaded;
			loaded.load( history.save( ) + "\r\n" );
			ok = ok && loaded.size( ) == 3 && loaded.at( 0 ) == "map sp_a1_intro1" && loaded.at( 2 ) == "noclip";

			// only the newest max_entries stay.
			for( std::size_t entry = 0; entry < console::History::max_entries + 5; ++entry )
				loaded.add( std::to_string( entry ).c_str( ) );
			return ok && loaded.size( ) == console::History::max_entries && loaded.at( 0 ) == "5";
		}

		console::Completions sample_completions( ) {
			console::Completions completions;
			completions.add( "sv_cheats", "Allow cheats on server", 0 );
			completions.add( "noclip", "Toggle. Player becomes non-solid and flies.\nMore.", 0 );
			completions.add( "cl_showpos", "Draw current position at top of screen", 0 );
			completions.add( "sv_gravity", "World gravity.", 0 );
			completions.add( "developer", "Set developer message level", 0 );
			completions.add( "sv_hidden", "", 1 << 4 );   // FCVAR_HIDDEN
			completions.add( "sv_devonly", "", 1 << 1 );  // FCVAR_DEVELOPMENTONLY
			completions.add( "SV_CHEATS", "a repeat", 0 );
			completions.add( "cheat_listener", "", 0 );
			completions.finish( );
			return completions;
		}

		bool test_completions( ) {
			const console::Completions      completions = sample_completions( );
			const console::command_entry_t* out[ 8 ]{ };

			// names starting with the word come first, then those containing it.
			// (SV_CHEATS repeats sv_cheats; the first spelling stays.)
			std::size_t count = completions.match( "CHEAT", out, 8 );
			bool        ok    = count == 2 && out[ 0 ]->m_name == "cheat_listener" && out[ 1 ]->m_name == "sv_cheats";
			count             = completions.match( "sv_", out, 8 );
			ok                = ok && count == 2 && out[ 0 ]->m_name == "sv_cheats" && out[ 1 ]->m_name == "sv_gravity";
			ok                = ok && completions.match( "sv_", out, 1 ) == 1 && completions.match( "O", out, 8 ) == 3 && out[ 0 ]->m_name == "cl_showpos";

			// hidden ones never match; blank input matches nothing.
			ok = ok && completions.match( "hidden", out, 8 ) == 0 && completions.match( "devonly", out, 8 ) == 0 && completions.match( "   ", out, 8 ) == 0;

			// with arguments typed, the command itself stays up with its help.
			count = completions.match( "noclip 1", out, 8 );
			ok    = ok && count == 1 && out[ 0 ]->m_name == "noclip" && out[ 0 ]->m_help.find( "Toggle." ) == 0;
			return ok && completions.match( "nocli 1", out, 8 ) == 0 && completions.size( ) == 6;
		}

		bool test_view( ) {
			ConsoleLog log;
			for( int line = 0; line < 50; ++line ) {
				char text[ 32 ];
				std::snprintf( text, sizeof( text ), line % 10 == 0 ? "portal %d\n" : "line %d\n", line );
				log.append( line == 49 ? console_kind_t::colored : console_kind_t::normal, 0x5B9DFF, text );
			}

			console::row_t rows[ 8 ]{ };
			// the newest first, its colour as text.
			console::view_result_t view = console::build_view( log, { "", 0, 0, false, 5 }, rows, 8 );
			bool                   ok   = view.m_rows == 8 && view.m_matching == 50 && view.m_scroll == 0 && text_is( rows[ 0 ].m_text, "line 49" ) && text_is( rows[ 7 ].m_text, "line 42" ) &&
			          text_is( rows[ 0 ].m_color, "#5B9DFF" ) && text_is( rows[ 1 ].m_color, "#C9CDD3" );

			// the filter, ignoring case.
			view = console::build_view( log, { "PORTAL", 0, 0, false, 5 }, rows, 8 );
			ok   = ok && view.m_rows == 5 && view.m_matching == 5 && text_is( rows[ 4 ].m_text, "portal 0" ) && text_is( rows[ 0 ].m_text, "portal 40" );

			// scrolled up, new lines don't move the view; past the top, a page still shows.
			view                         = console::build_view( log, { "", 10, 0, false, 5 }, rows, 8 );
			const std::uint64_t anchor   = view.m_newest;
			const bool          scrolled = view.m_scroll == 10 && text_is( rows[ 0 ].m_text, "line 39" );
			log.append( console_kind_t::normal, 0, "new 1\nnew 2\n" );
			view = console::build_view( log, { "", 10, anchor, true, 5 }, rows, 8 );
			ok   = ok && scrolled && view.m_scroll == 12 && text_is( rows[ 0 ].m_text, "line 39" );
			view = console::build_view( log, { "", 1000, 0, false, 5 }, rows, 8 );
			ok   = ok && view.m_scroll == 47 && view.m_rows == 5 && text_is( rows[ 4 ].m_text, "portal 0" );

			// tabs to the next multiple of four.
			log.append( console_kind_t::normal, 0, "a\tb\n" );
			view = console::build_view( log, { "", 0, 0, false, 5 }, rows, 1 );
			return ok && view.m_rows == 1 && text_is( rows[ 0 ].m_text, "a   b" );
		}

		struct fake_game_t {
			ConsoleLog                    m_log;
			bool                          m_have_log{ true };
			std::string                   m_ran;
			static constexpr std::int32_t grave_code{ 57 };  // the engine's KEY_BACKQUOTE
		};

		console::console_sources_t fake_sources( Ui& ui, Events& events, Config& config, fake_game_t& game, const std::string& history ) {
			console::console_sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_events  = &events;
			sources.m_config  = &config;
			sources.m_context = &game;
			sources.m_log     = []( void* context ) -> ConsoleLog* {
                auto& game = *static_cast< fake_game_t* >( context );
                return game.m_have_log ? &game.m_log : nullptr;
			};
			sources.m_binding = []( void*, std::int32_t code ) -> const char* {
				return code == fake_game_t::grave_code ? "toggleconsole" : code == 12 ? "+jump"
				                                                                      : nullptr;
			};
			sources.m_run = []( void* context, const char* line ) {
				static_cast< fake_game_t* >( context )->m_ran += std::string{ line } + ";";
			};
			sources.m_history_path = history;
			return sources;
		}

		// the console key (its toggleconsole bind) and the console's own key
		// are taken from everyone else; other keys aren't. without output
		// to show, no key is taken: the game's own console opens.
		bool test_shortcut( ) {
			Ui               ui;
			Events           events;
			Config           config;
			fake_game_t      game;
			console::Console console;
			game_state_t     state{ };
			bool             ok = console.install( fake_sources( ui, events, config, game, "" ) ) && events.listener_count( event_t::frame ) == 1;
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );

			constexpr std::int32_t ui_grave{ 44 };  // RmlUi's KI_OEM_3
			ok = ok && console::Console::on_shortcut( &console, ui_grave, true ) && console::Console::on_shortcut( &console, ui_grave, false ) &&
			     !console::Console::on_shortcut( &console, ui_key::a, true ) && !console::Console::on_shortcut( &console, ui_key::f1, true );

			// the own key, once the binds are read again.
			const setting_id_t key = config.find( console::Console::key_setting );
			ok                     = ok && key != invalid_setting && config.set_key( key, 92 );  // F1's engine code
			for( std::uint32_t frame = 0; frame < console::Console::binding_interval_frames; ++frame )
				events.dispatch( frame_event_t{ frame, 0.0f, &state } );
			ok = ok && console::Console::on_shortcut( &console, ui_key::f1, true );

			// no UI here: the toggle can't open it, and nothing breaks.
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			ok = ok && !console.showing( );

			game.m_have_log = false;
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			ok = ok && !console::Console::on_shortcut( &console, ui_grave, true );

			console.set_enabled( false );
			game.m_have_log = true;
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			ok = ok && !console::Console::on_shortcut( &console, ui_grave, true ) && !console.open( );

			console.remove( );
			return ok && events.listener_count( event_t::frame ) == 0;
		}

		// what Enter runs joins the history, which the user data keeps.
		bool test_history_file( ) {
			TempFolder        folder{ "console" };
			const std::string path = folder.file( "console_history.txt" );
			Ui                ui;
			Events            events;
			Config            config;
			fake_game_t       game;
			{
				console::Console console;
				bool             ok = console.install( fake_sources( ui, events, config, game, path ) );
				console.set_input( "sv_cheats 1" );
				console.submit( );
				console.text( "noclip" );
				console.key( ui_key::enter, false, false );
				console.key( ui_key::enter, false, false );  // blank: not kept
				ok = ok && console.history_size( ) == 2;
				console.remove( );
				if( !ok )
					return false;
			}

			std::string      saved;
			console::Console console;
			const bool       ok = read_file( path, saved ) && saved == "sv_cheats 1\nnoclip\n" && console.install( fake_sources( ui, events, config, game, path ) ) &&
			                console.history_size( ) == 2;
			console.remove( );
			return ok;
		}

		// the takeover hooks only once the client module is there; never in a test.
		bool test_takeover( ) {
			Events                     events;
			ConsoleTakeover            takeover;
			ConsoleTakeover::sources_t sources{ };
			sources.m_events = &events;
			sources.m_open   = []( void* ) {
                return true;
			};
			if( !ConsoleTakeover::supported( ) )
				return !takeover.install( sources ) && events.listener_count( event_t::frame ) == 0;

			const bool   refused   = !takeover.install( { &events, nullptr, nullptr, nullptr } );
			const bool   installed = takeover.install( sources ) && events.listener_count( event_t::frame ) == 1;
			game_state_t state{ };
			for( std::uint32_t frame = 0; frame <= ConsoleTakeover::find_interval_frames; ++frame )
				events.dispatch( frame_event_t{ frame, 0.0f, &state } );
			const bool waiting = !takeover.hooked( ) && events.listener_count( event_t::frame ) == 1;

			takeover.remove( );
			return refused && installed && waiting && events.listener_count( event_t::frame ) == 0;
		}

		const test_t tests[]{
		    { "console log lines", &test_log_lines },
		    { "console log long lines", &test_log_long_lines },
		    { "console line editor", &test_line_editor },
		    { "console paste line", &test_paste_line },
		    { "console history", &test_history },
		    { "console completions", &test_completions },
		    { "console view", &test_view },
		    { "console shortcut", &test_shortcut },
		    { "console history file", &test_history_file },
		    { "console takeover waits for the client", &test_takeover },
		};
	}

	test_table_t console_tests( ) noexcept {
		return make_table( tests );
	}
}
