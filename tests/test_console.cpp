#include "config.h"
#include "console.h"
#include "console/console.h"
#include "console/console_completion.h"
#include "console/console_logic.h"
#include "console_capture.h"
#include "console_log.h"
#include "console_takeover.h"
#include "events.h"
#include "fake_object.h"
#include "files.h"
#include "frontend_interface.h"
#include "game_state.h"
#include "inputsystem/button_code.h"
#include "screen_input.h"
#include "test_support.h"
#include "tests.h"
#include "text.h"
#include "ui.h"
#include "vmt.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include <RmlUi/Core/Input.h>

namespace p2sr::tests {
	namespace {
		// log visitor: adds one line and a '|' to the string.
		bool join_line( void* context, const console_line_t& line ) {
			auto& text = *static_cast< std::string* >( context );
			text += std::string{ line.m_text, line.m_length } + "|";

			return true;
		}

		// the lines from the newest back, joined with '|'.
		std::string newest_lines( const ConsoleLog& log ) {
			std::string out;
			log.visit( &join_line, &out );

			return out;
		}

		// log visitor: keeps the newest line and stops.
		bool keep_newest( void* context, const console_line_t& line ) {
			*static_cast< const console_line_t** >( context ) = &line;
			return false;
		}

		// log visitor: keeps the text of the last line visited, the oldest one.
		bool keep_text( void* context, const console_line_t& line ) {
			*static_cast< std::string* >( context ) = line.m_text;
			return true;
		}

		// log visitor: keeps the sequence of the last line visited, the oldest one.
		bool keep_sequence( void* context, const console_line_t& line ) {
			*static_cast< std::uint64_t* >( context ) = line.m_sequence;
			return true;
		}

		// the two slots a long print became.
		struct seen_slots_t {
			std::string m_lines[ 2 ];
			bool        m_continued[ 2 ]{ };
			std::size_t m_count{ };
		};

		// log visitor: notes each slot's text, and whether it goes on with the same colour.
		bool keep_slot( void* context, const console_line_t& line ) {
			auto& seen = *static_cast< seen_slots_t* >( context );

			if( seen.m_count < 2 ) {
				seen.m_lines[ seen.m_count ]     = std::string{ line.m_text, line.m_length };
				seen.m_continued[ seen.m_count ] = line.m_continued && line.m_kind == console_kind_t::colored &&
				                                   line.m_color == 0x123456;
			}

			++seen.m_count;
			return true;
		}

		// prints end lines at '\n', an open line takes the next print, control
		// characters go, and the oldest lines drop out of the fixed ring.
		bool test_log_lines( ) {
			// the lines as printed, newest first.
			ConsoleLog log;
			log.append( console_kind_t::normal, 0, "first\nsec" );
			log.append( console_kind_t::normal, 0, "ond\r\n\n" );
			log.append( console_kind_t::colored, 0xFF8000, "orange\tline\x01\n" );
			if( !( log.count( ) == 4 && newest_lines( log ) == "orange\tline||second|first|" ) )
				return false;

			// the open line keeps the colour it started with.
			const std::uint64_t revision = log.revision( );
			log.append( console_kind_t::developer, 0, "dev " );
			log.append( console_kind_t::colored, 0x00FF00, "still dev\n" );
			const console_line_t* newest{ };
			log.visit( &keep_newest, &newest );

			// it keeps the colour and kind it started with.
			if( !( log.revision( ) > revision && newest && newest->m_kind == console_kind_t::developer &&
			       text_is( newest->m_text, "dev still dev" ) ) )
				return false;

			// ten more lines than the ring holds: the ten oldest are gone.
			for( std::size_t line = 0; line < ConsoleLog::line_capacity + 10; ++line ) {
				char text[ 32 ];
				std::snprintf( text, sizeof( text ), "line %zu\n", line );
				log.append( console_kind_t::normal, 0, text );
			}

			std::string oldest;
			log.visit( &keep_text, &oldest );
			if( !( log.count( ) == ConsoleLog::line_capacity && oldest == "line 10" ) )
				return false;

			// clear leaves nothing.
			log.clear( );
			return log.count( ) == 0 && newest_lines( log ).empty( );
		}

		// what stands before a line's count.
		const std::string times_sign{ "  \xC3\x97" };

		// log visitor: how often each line came, the newest first.
		bool keep_times( void* context, const console_line_t& line ) {
			*static_cast< std::string* >( context ) += std::to_string( line.m_times ) + "|";
			return true;
		}

		std::string newest_times( const ConsoleLog& log ) {
			std::string out;
			log.visit( &keep_times, &out );

			return out;
		}

		// a line that repeats the one before it is counted there: not with another line or colour between, and no blank
		// ones. a long one counts at its end, and spam doesn't push older lines out.
		bool test_log_repeats( ) {
			ConsoleLog log;
			log.append( console_kind_t::normal, 0, "first\nspam\nspam\nsp" );
			log.append( console_kind_t::normal, 0, "am\n\n\nspam\n" );
			log.append( console_kind_t::developer, 0, "spam\n" );

			if( !( newest_lines( log ) == "spam|spam|||spam|first|" && newest_times( log ) == "1|1|1|1|3|1|" ) )
				return false;

			for( std::size_t line = 0; line < ConsoleLog::line_capacity + 10; ++line )
				log.append( console_kind_t::developer, 0, "spam\n" );

			const std::string text = std::string( console_line_t::text_capacity + 10, 'a' ) + "\n";
			log.append( console_kind_t::normal, 0, text.c_str( ) );
			log.append( console_kind_t::normal, 0, text.c_str( ) );

			if( !( log.count( ) == 8 && newest_times( log ) == "2|1|8203|1|1|1|3|1|" ) )
				return false;

			// it shows after the text, and is copied with the line's end.
			console::row_t rows[ 3 ]{ };
			console::build_view( log, { "", 0, 0, false, 5 }, rows, 3 );

			console::OutputSelection selection;
			selection.select_all( );
			std::size_t       lines{ };
			const std::string copied = console::selection_text( log, "first", selection, lines ) +
			                           console::selection_text( log, "spam", selection, lines );

			return rows[ 2 ].m_text + std::string{ rows[ 2 ].m_times } == "spam" + times_sign + "8203" &&
			       !rows[ 1 ].m_times[ 0 ] &&
			       copied == "firstspam" + times_sign + "3\nspam\nspam" + times_sign + "8203";
		}

		// one print is one message: over four lines it starts folded, a shorter one open, and a click turns either. a
		// filter finds the folded lines too, and copying takes them along.
		bool test_folded_messages( ) {
			ConsoleLog log;
			log.append( console_kind_t::normal, 0, "before\n" );
			log.append( console_kind_t::normal, 0, "long\n2\n3\n4\n5\n" );
			log.append( console_kind_t::normal, 0, "short\nend\n" );

			std::vector< std::uint64_t > toggled;
			console::row_t               rows[ 8 ]{ };
			console::view_request_t      request{ "", 0, 0, false, 2, &toggled };

			console::view_result_t view = console::build_view( log, request, rows, 8 );
			if( !( view.m_rows == 4 && view.m_matching == 8 && text_is( rows[ 1 ].m_button, "Fold" ) &&
			       !rows[ 0 ].m_button[ 0 ] && text_is( rows[ 2 ].m_text, "long" ) &&
			       text_is( rows[ 2 ].m_button, "4 more lines" ) && rows[ 2 ].m_fold.m_folded && !rows[ 3 ].m_button[ 0 ] ) )
				return false;

			// past the top, a page of what shows.
			request.m_scroll = 100;
			view             = console::build_view( log, request, rows, 8 );
			if( !( view.m_scroll == 2 && view.m_rows == 2 && text_is( rows[ 1 ].m_text, "before" ) ) )
				return false;

			// both turned.
			request.m_scroll = 0;
			toggled          = { rows[ 0 ].m_line, rows[ 0 ].m_line + 5 };
			view             = console::build_view( log, request, rows, 8 );
			if( !( view.m_rows == 7 && text_is( rows[ 0 ].m_button, "1 more line" ) && text_is( rows[ 1 ].m_text, "5" ) &&
			       text_is( rows[ 5 ].m_button, "Fold" ) && !rows[ 5 ].m_fold.m_folded ) )
				return false;

			// it opens over the rows below it, goes up for what doesn't fit there, and never out of the top.
			if( !( console::fold_scroll( 3, { 4, true }, 9, 20 ) == 7 && console::fold_scroll( 0, { 4, true }, 1, 20 ) == 1 &&
			       console::fold_scroll( 0, { 30, true }, 1, 20 ) == 10 ) )
				return false;

			if( !( console::fold_scroll( 7, { 4, false }, 9, 20 ) == 3 && console::fold_scroll( 1, { 4, false }, 5, 20 ) == 0 ) )
				return false;

			toggled.clear( );
			request.m_filter = "4";
			view             = console::build_view( log, request, rows, 8 );
			if( !( view.m_rows == 1 && text_is( rows[ 0 ].m_text, "4" ) && !rows[ 0 ].m_button[ 0 ] ) )
				return false;

			// a folded long line still says how often it came.
			const std::string text = std::string( console_line_t::text_capacity * 5, 'a' ) + "\n";
			log.append( console_kind_t::normal, 0, text.c_str( ) );
			log.append( console_kind_t::normal, 0, text.c_str( ) );
			request.m_filter = "";
			view             = console::build_view( log, request, rows, 8 );

			return view.m_rows == 5 && rows[ 0 ].m_fold.m_folded && rows[ 0 ].m_times == times_sign + "2";
		}

		// printed line by line, the indented lines and the braces after a title belong to it; none after a blank line.
		bool test_indented_messages( ) {
			ConsoleLog log;

			for( const char* text : { "title\n", "  settings {\n", "\tmap sp_a1\n", "  }\n", "{\n", "}\n", "next\n", "\n",
			                          "  alone\n" } )
				log.append( console_kind_t::developer, 0, text );

			console::row_t               rows[ 8 ]{ };
			const console::view_result_t view = console::build_view( log, { "", 0, 0, false, 5 }, rows, 8 );

			return view.m_rows == 4 && text_is( rows[ 3 ].m_text, "title" ) && rows[ 3 ].m_fold.m_more == 5 &&
			       rows[ 3 ].m_fold.m_folded && rows[ 2 ].m_fold.m_more == 0 && rows[ 0 ].m_fold.m_more == 0;
		}

		// a line longer than a slot goes on in the next one, a UTF-8
		// character never cut in two.
		bool test_log_long_lines( ) {
			// one print two bytes longer than a slot.
			ConsoleLog  log;
			std::string text( console_line_t::text_capacity - 2, 'a' );
			text += "\xC3\xA9z\n";  // é lands across the slot's end
			log.append( console_kind_t::colored, 0x123456, text.c_str( ) );

			// collect the two slots it became.
			seen_slots_t seen;
			log.visit( &keep_slot, &seen );

			// the second slot is marked as going on, and the é starts it whole.
			return seen.m_count == 2 && seen.m_lines[ 0 ] == "\xC3\xA9z" && seen.m_continued[ 0 ] &&
			       !seen.m_continued[ 1 ] && seen.m_lines[ 1 ] == std::string( console_line_t::text_capacity - 2, 'a' );
		}

		bool test_line_editor( ) {
			// typing, moving and deleting.
			console::LineEditor editor;
			if( !( editor.insert( "sv_cheats" ) && editor.caret( ) == 9 ) )
				return false;

			if( !( editor.home( ) && !editor.left( ) && editor.insert( "]" ) &&
			       text_is( editor.text( ), "]sv_cheats" ) ) )
				return false;

			if( !( editor.end( ) && editor.insert( " 1" ) && editor.backspace( ) &&
			       text_is( editor.text( ), "]sv_cheats " ) ) )
				return false;

			if( !( editor.home( ) && editor.erase( ) && text_is( editor.text( ), "sv_cheats " ) &&
			       editor.caret( ) == 0 ) )
				return false;

			// whole UTF-8 characters, no control characters.
			editor.set( "a\xC3\xA9" );
			if( !( editor.length( ) == 3 && editor.left( ) && editor.caret( ) == 1 && editor.backspace( ) &&
			       text_is( editor.text( ), "\xC3\xA9" ) ) )
				return false;

			if( !( !editor.insert( "\x01\n" ) && !editor.insert( "\xC3" ) && editor.right( ) &&
			       editor.caret( ) == 2 ) )
				return false;

			// full: what doesn't fit is left out.
			editor.set( std::string( console::LineEditor::capacity + 20, 'x' ).c_str( ) );
			if( !( editor.length( ) == console::LineEditor::capacity - 1 && !editor.insert( "y" ) ) )
				return false;

			editor.clear( );

			return editor.length( ) == 0 && editor.caret( ) == 0;
		}

		// Shift and the arrows, a drag (place) and Ctrl+A select; typing,
		// Backspace and Cut replace or take out the selection.
		bool test_line_editor_selection( ) {
			// shift and the left arrow three times selects the number.
			console::LineEditor editor;
			editor.set( "sv_gravity 300" );
			if( !( !editor.selected( ) && editor.left( true ) && editor.left( true ) && editor.left( true ) &&
			       editor.selected( ) && editor.selection( ) == "300" ) )
				return false;

			if( !( editor.selection_start( ) == 11 && editor.selection_end( ) == 14 && editor.caret( ) == 11 ) )
				return false;

			// typing replaces it.
			if( !( editor.insert( "600" ) && text_is( editor.text( ), "sv_gravity 600" ) && !editor.selected( ) &&
			       editor.caret( ) == 14 ) )
				return false;

			// a move without Shift collapses it towards its side.
			editor.home( true );
			if( !( editor.selection( ) == "sv_gravity 600" && editor.right( ) && !editor.selected( ) &&
			       editor.caret( ) == 14 ) )
				return false;

			editor.place( 3, false );
			editor.place( 10, true );
			if( !( editor.selection( ) == "gravity" && editor.left( ) && editor.caret( ) == 3 &&
			       !editor.selected( ) ) )
				return false;

			// cut: its text, then gone; Backspace and Delete take a selection whole.
			editor.select_all( );
			if( !( editor.selection( ) == "sv_gravity 600" && editor.erase_selection( ) && editor.length( ) == 0 &&
			       !editor.erase_selection( ) ) )
				return false;

			editor.set( "noclip 1" );
			editor.place( 0, false );
			editor.place( 7, true );
			if( !( editor.backspace( ) && text_is( editor.text( ), "1" ) && editor.caret( ) == 0 ) )
				return false;

			editor.set( "abc" );
			editor.end( );
			editor.left( true );
			if( !( editor.erase( ) && text_is( editor.text( ), "ab" ) ) )
				return false;

			// a place inside a UTF-8 character goes to its start; past the end, to the end.
			editor.set( "a\xC3\xA9z" );
			editor.place( 2, false );
			if( editor.caret( ) != 1 )
				return false;

			editor.place( 99, true );

			return editor.selection( ) == "\xC3\xA9z";
		}

		// a drag across lines selects from the press to the mouse, whichever
		// way it went; Ctrl+A selects every line.
		bool test_output_selection( ) {
			// nothing is selected at first.
			console::OutputSelection selection;
			std::size_t              from{ };
			std::size_t              to{ };
			if( !( selection.empty( ) && !selection.range( 5, 10, from, to ) ) )
				return false;

			// a press alone selects nothing.
			selection.start( { 7, 4 } );
			if( !( selection.empty( ) && !selection.range( 7, 10, from, to ) ) )
				return false;

			// dragged up to an older line: from there to the press.
			selection.extend( { 5, 2 } );
			if( !( !selection.empty( ) && selection.range( 5, 10, from, to ) && from == 2 && to == 10 ) )
				return false;

			if( !( selection.range( 6, 8, from, to ) && from == 0 && to == 8 ) )
				return false;

			if( !( selection.range( 7, 10, from, to ) && from == 0 && to == 4 ) )
				return false;

			if( !( !selection.range( 4, 10, from, to ) && !selection.range( 8, 10, from, to ) ) )
				return false;

			// within one line, the offsets clamped to its length.
			selection.start( { 3, 9 } );
			selection.extend( { 3, 2 } );
			if( !( selection.range( 3, 5, from, to ) && from == 2 && to == 5 ) )
				return false;

			selection.select_all( );
			if( !( !selection.empty( ) && selection.range( 0, 6, from, to ) && from == 0 && to == 6 &&
			       selection.range( 99, 0, from, to ) ) )
				return false;

			selection.clear( );

			return selection.empty( );
		}

		// the copied text: the selected parts, oldest first, a line each, and
		// only the lines the filter shows.
		bool test_selection_text( ) {
			// five lines, and the first one's sequence.
			ConsoleLog log;
			log.append( console_kind_t::normal, 0, "zero\nportal one\ntwo\tx\nportal three\nfour\n" );
			std::uint64_t first{ };
			log.visit( &keep_sequence, &first );

			console::OutputSelection selection;
			std::size_t              lines{ };
			if( !( console::selection_text( log, "", selection, lines ).empty( ) && lines == 0 ) )
				return false;

			// from "one" to "th" of three; the tab shows as spaces, as on screen.
			selection.start( { first + 3, 9 } );
			selection.extend( { first + 1, 7 } );
			if( !( console::selection_text( log, "", selection, lines ) == "one\ntwo x\nportal th" && lines == 3 ) )
				return false;

			// filtered: the lines between that don't show aren't copied.
			if( !( console::selection_text( log, "PORTAL", selection, lines ) == "one\nportal th" && lines == 2 ) )
				return false;

			selection.select_all( );
			if( !( console::selection_text( log, nullptr, selection, lines ) ==
			           "zero\nportal one\ntwo x\nportal three\nfour" &&
			       lines == 5 ) )
				return false;

			// a print longer than a slot comes back as the one line it was.
			ConsoleLog  long_log;
			std::string text( console_line_t::text_capacity + 10, 'a' );
			long_log.append( console_kind_t::normal, 0, ( text + "\nend\n" ).c_str( ) );

			return console::selection_text( long_log, "", selection, lines ) == text + "\nend" && lines == 3;
		}

		// the screen's rows split around the selection.
		bool test_mark_rows( ) {
			// three lines, built into rows.
			ConsoleLog log;
			log.append( console_kind_t::normal, 0, "alpha\nbravo\ncharlie\n" );
			console::row_t               rows[ 3 ]{ };
			const console::view_result_t view = console::build_view( log, { "", 0, 0, false, 5 }, rows, 3 );

			// rows come unmarked; rows[ 0 ] is the newest, charlie.
			if( !( view.m_rows == 3 && text_is( rows[ 0 ].m_before, "charlie" ) && rows[ 0 ].m_marked[ 0 ] == '\0' ) )
				return false;

			console::OutputSelection selection;
			selection.start( { rows[ 2 ].m_line, 2 } );
			selection.extend( { rows[ 0 ].m_line, 4 } );
			console::mark_rows( rows, 3, selection );
			if( !( text_is( rows[ 2 ].m_before, "al" ) && text_is( rows[ 2 ].m_marked, "pha" ) &&
			       text_is( rows[ 2 ].m_after, "" ) ) )
				return false;

			if( !( text_is( rows[ 1 ].m_before, "" ) && text_is( rows[ 1 ].m_marked, "bravo" ) &&
			       text_is( rows[ 1 ].m_after, "" ) ) )
				return false;

			if( !( text_is( rows[ 0 ].m_before, "" ) && text_is( rows[ 0 ].m_marked, "char" ) &&
			       text_is( rows[ 0 ].m_after, "lie" ) ) )
				return false;

			// cleared, the rows are unmarked again.
			selection.clear( );
			console::mark_rows( rows, 3, selection );

			return text_is( rows[ 1 ].m_before, "bravo" ) && rows[ 1 ].m_marked[ 0 ] == '\0' &&
			       text_is( rows[ 1 ].m_text, "bravo" );
		}

		// a field as the screen shows it: the caret on the selection's side.
		bool test_view_field( ) {
			// nothing selected: all the text is before the caret.
			console::LineEditor   editor;
			console::field_view_t view{ };
			editor.set( "echo hi" );
			console::view_field( editor, view );
			if( !( text_is( view.m_before, "echo hi" ) && text_is( view.m_marked, "" ) &&
			       text_is( view.m_after, "" ) && !view.m_caret_first ) )
				return false;

			// selected leftwards the caret comes first, rightwards last.
			editor.left( true );
			editor.left( true );
			console::view_field( editor, view );
			if( !( text_is( view.m_before, "echo " ) && text_is( view.m_marked, "hi" ) &&
			       text_is( view.m_after, "" ) && view.m_caret_first ) )
				return false;

			editor.place( 1, false );
			editor.place( 3, true );
			console::view_field( editor, view );

			return text_is( view.m_before, "e" ) && text_is( view.m_marked, "ch" ) &&
			       text_is( view.m_after, "o hi" ) && !view.m_caret_first;
		}

		// clipboard text becomes one line: one line keeps its spacing, several
		// are trimmed and joined as separate commands, blank ones dropped.
		bool test_paste_line( ) {
			if( !( console::paste_line( nullptr ).empty( ) && console::paste_line( "" ).empty( ) &&
			       console::paste_line( "\r\n\n  \t\n" ).empty( ) ) )
				return false;

			if( !( console::paste_line( " sv_cheats 1 " ) == " sv_cheats 1 " &&
			       console::paste_line( "noclip\r\n" ) == "noclip" ) )
				return false;

			if( console::paste_line( "\n\nbind\tf \"+jump\"\n" ) != "bind f \"+jump\"" )
				return false;

			if( console::paste_line( "sv_cheats 1\r\n\r\n  noclip  \n\tgod\n" ) != "sv_cheats 1; noclip; god" )
				return false;

			const std::string controls{ 'a', '\x01', 'b', '\x7F', 'c' };
			if( !( console::paste_line( controls.c_str( ) ) == "abc" &&
			       console::paste_line( "\xC3\xA9t\xC3\xA9" ) == "\xC3\xA9t\xC3\xA9" ) )
				return false;

			// what goes into a full line is cut there, in whole characters.
			console::LineEditor editor;
			editor.set( "echo " );
			if( !( editor.insert( console::paste_line( "one\ntwo" ).c_str( ) ) &&
			       text_is( editor.text( ), "echo one; two" ) ) )
				return false;

			editor.set( std::string( console::LineEditor::capacity - 2, 'x' ).c_str( ) );

			return !editor.insert( console::paste_line( "\xC3\xA9" ).c_str( ) ) &&
			       editor.length( ) == console::LineEditor::capacity - 2;
		}

		bool test_history( ) {
			// blanks and repeats aren't kept.
			console::History history;
			history.add( "map sp_a1_intro1" );
			history.add( "  " );
			history.add( "sv_cheats 1" );
			history.add( "sv_cheats 1" );
			history.add( " noclip " );
			if( !( history.size( ) == 3 && history.at( 2 ) == "noclip" ) )
				return false;

			// back from the newest, and forward past it to the draft.
			if( !( text_is( history.older( ), "noclip" ) && text_is( history.older( ), "sv_cheats 1" ) &&
			       text_is( history.older( ), "map sp_a1_intro1" ) && !history.older( ) && history.browsing( ) ) )
				return false;

			if( !( text_is( history.newer( ), "sv_cheats 1" ) && text_is( history.newer( ), "noclip" ) &&
			       !history.newer( ) && !history.browsing( ) && !history.newer( ) ) )
				return false;

			// what is saved loads back.
			console::History loaded;
			loaded.load( history.save( ) + "\r\n" );
			if( !( loaded.size( ) == 3 && loaded.at( 0 ) == "map sp_a1_intro1" && loaded.at( 2 ) == "noclip" ) )
				return false;

			// only the newest max_entries stay.
			for( std::size_t entry = 0; entry < console::History::max_entries + 5; ++entry )
				loaded.add( std::to_string( entry ).c_str( ) );

			return loaded.size( ) == console::History::max_entries && loaded.at( 0 ) == "5";
		}

		console::Completions sample_completions( ) {
			console::Completions completions;
			completions.add( "sv_cheats", "Allow cheats on server", 0 );
			completions.add( "noclip", "Toggle. Player becomes non-solid and flies.\nMore.", 0 );
			completions.add( "cl_showpos", "Draw current position at top of screen", 0 );
			completions.add( "sv_gravity", "World gravity.", 0 );
			completions.add( "developer", "Set developer message level", 0 );
			completions.add( "sv_hidden", "", sdk::FCVAR_HIDDEN );
			completions.add( "sv_devonly", "", sdk::FCVAR_DEVELOPMENTONLY );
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
			if( !( count == 2 && out[ 0 ]->m_name == "cheat_listener" && out[ 1 ]->m_name == "sv_cheats" ) )
				return false;

			count = completions.match( "sv_", out, 8 );
			if( !( count == 2 && out[ 0 ]->m_name == "sv_cheats" && out[ 1 ]->m_name == "sv_gravity" ) )
				return false;

			if( !( completions.match( "sv_", out, 1 ) == 1 && completions.match( "O", out, 8 ) == 3 &&
			       out[ 0 ]->m_name == "cl_showpos" ) )
				return false;

			// hidden ones never match; no name at all matches nothing, a blank one everything.
			if( !( completions.match( "hidden", out, 8 ) == 0 && completions.match( "devonly", out, 8 ) == 0 &&
			       completions.match( nullptr, out, 8 ) == 0 && completions.match( " ", out, 8 ) == 6 ) )
				return false;

			// with arguments typed, the command itself stays up with its help.
			count = completions.match( "noclip 1", out, 8 );
			if( !( count == 1 && out[ 0 ]->m_name == "noclip" && out[ 0 ]->m_help.find( "Toggle." ) == 0 ) )
				return false;

			return completions.match( "nocli 1", out, 8 ) == 0 && completions.size( ) == 6;
		}

		// a line, what its end completes, and the line with that picked.
		struct completed_t {
			const char*          m_typed;
			console::completes_t m_kind;
			const char*          m_pick;
			const char*          m_line;
		};

		bool completes( const completed_t& expected ) {
			const console::completing_t part = console::completing( expected.m_typed );

			return part.m_kind == expected.m_kind &&
			       console::completed_line( expected.m_typed, expected.m_pick ) == expected.m_line;
		}

		// a command, its arguments, a bind's key and the commands a bind runs, each the last of its line.
		bool test_completed_lines( ) {
			using console::completes_t;

			const completed_t lines[]{
			    // one command, then the next after a ';' outside quotes.
			    { "nocl", completes_t::command, "noclip", "noclip " },
			    { " map sp_a1", completes_t::arguments, "map sp_a1_intro1", " map sp_a1_intro1" },
			    { "noclip; p2sr_sn", completes_t::command, "p2sr_snap", "noclip; p2sr_snap " },
			    { "noclip;map sp", completes_t::arguments, "map sp_a1_intro1", "noclip;map sp_a1_intro1" },
			    { "say \"a; b", completes_t::arguments, "say x", "say x" },

			    // a bind's key.
			    { "bind", completes_t::command, "bind", "bind " },
			    { "bind ", completes_t::key, "f", "bind f " },
			    { "BIND mw", completes_t::key, "MWHEELUP", "BIND MWHEELUP " },
			    { "bind \"mw", completes_t::key, "MWHEELUP", "bind MWHEELUP " },
			    { "noclip; unbind ", completes_t::bound_key, "f", "noclip; unbind f " },
			    { "BindToggle ", completes_t::key, "f", "BindToggle f " },
			    { "bind f \"bindtoggle mw", completes_t::key, "MWHEELUP", "bind f \"bindtoggle MWHEELUP " },

			    // what it runs: in quotes once it is more than one word, unless one is open.
			    { "bind f ", completes_t::command, "noclip", "bind f noclip " },
			    { "bind \"f\" no", completes_t::command, "noclip", "bind \"f\" noclip " },
			    { "bind f p2sr_snap ne", completes_t::arguments, "p2sr_snap next", "bind f \"p2sr_snap next\"" },
			    { "bind f \"p2sr_sn", completes_t::command, "p2sr_snap", "bind f \"p2sr_snap " },
			    { "bind f \"p2sr_snap ne", completes_t::arguments, "p2sr_snap next", "bind f \"p2sr_snap next" },
			    { "bind f \"noclip; p2sr_l", completes_t::command, "p2sr_load", "bind f \"noclip; p2sr_load " },
			    { "bind f noclip; p2sr_l", completes_t::command, "p2sr_load", "bind f noclip; p2sr_load " },
			};

			for( const completed_t& line : lines ) {
				if( !completes( line ) )
					return false;
			}

			// nothing is listed before anything is typed, except what a key can run.
			const bool nothing = !console::typed_name( "" ) && !console::typed_name( "noclip; " ) &&
			                     !console::typed_name( nullptr ) && !console::typed_name( "bind f" );
			const char* bound = console::typed_name( "bind f " );

			// a bind that is closed is done.
			const bool closed = console::completing( "bind f \"noclip\"" ).m_kind == completes_t::arguments;

			return nothing && bound && !bound[ 0 ] && closed;
		}

		// the values of a game's few variables, sv_gravity and name changed from their defaults. everything else is a
		// command.
		const char* fake_value( void*, const char* name ) {
			if( equal_without_case( name, "sv_cheats" ) )
				return "0";

			if( equal_without_case( name, "sv_gravity" ) )
				return "800";

			if( equal_without_case( name, "name" ) )
				return "Chell Doe";

			return equal_without_case( name, "con_logfile" ) ? "" : nullptr;
		}

		const char* fake_default( void*, const char* name ) {
			if( equal_without_case( name, "sv_gravity" ) )
				return "600";

			return equal_without_case( name, "name" ) ? "unnamed" : fake_value( nullptr, name );
		}

		// what is listed for the end of a line, "<the line after the pick> (<what stands beside it>)" each.
		std::string listed( const char* typed ) {
			const console::completing_t part = console::completing( typed );
			if( part.m_kind != console::completes_t::arguments )
				return "no arguments";

			const console::Completions              names = sample_completions( );
			const console::variables_t              variables{ &names, &fake_value, &fake_default, nullptr };
			std::vector< console::command_entry_t > found;
			console::list_arguments( typed + part.m_start, part.m_bind, variables, found );

			std::string lines;
			for( const console::command_entry_t& entry : found )
				lines += console::completed_line( typed, entry.m_name ) + " (" + entry.m_help + ")|";

			return lines;
		}

		// after a variable: its value now and its default, where they start with what is typed.
		bool test_listed_values( ) {
			const bool both  = listed( "sv_gravity " ) == "sv_gravity 800 (Its value now)|sv_gravity 600 (Its default)|";
			const bool typed = listed( "noclip; SV_GRAVITY 6" ) == "noclip; SV_GRAVITY 600 (Its default)|" &&
			                   listed( "sv_gravity 7" ).empty( );
			const bool same = listed( "sv_cheats " ) == "sv_cheats 0 (Its value now, the default)|";

			// in a bind: the quotes it needs, unless they are open.
			const bool bound =
			    listed( "bind f sv_cheats " ) == "bind f \"sv_cheats 0\" (Its value now, the default)|" &&
			    listed( "bind f \"noclip; sv_gravity 8" ) == "bind f \"noclip; sv_gravity 800 (Its value now)|";

			// a value of two words, or of none, has quotes of its own, which a bind has no room for.
			const bool quoted = listed( "name \"ch" ) == "name \"Chell Doe\" (Its value now)|" &&
			                    listed( "con_logfile " ) == "con_logfile \"\" (Its value now, the default)|" &&
			                    listed( "bind f name " ) == "bind f \"name unnamed\" (Its default)|";

			// a command has none.
			return both && typed && same && bound && quoted && listed( "noclip " ).empty( );
		}

		// the commands that take a variable list the variables, and no command.
		bool test_listed_variables( ) {
			const std::string cheats  = "sv_cheats (Allow cheats on server)|";
			const std::string gravity = "sv_gravity (World gravity.)|";

			const bool all = listed( "toggle " ) == "toggle " + cheats + "toggle " + gravity &&
			                 listed( "incrementvar " ) == "incrementvar " + cheats + "incrementvar " + gravity &&
			                 listed( "MULTVAR " ) == "MULTVAR " + cheats + "MULTVAR " + gravity;

			// the names that start with what is typed, and those that contain it; a command that does isn't one.
			const bool typed = listed( "toggle sv_g" ) == "toggle " + gravity &&
			                   listed( "toggle cheat" ) == "toggle " + cheats && listed( "toggle noc" ).empty( );

			// BindToggle's key comes first.
			const bool key = listed( "BindToggle f" ) == "no arguments" &&
			                 listed( "BindToggle f sv_g" ) == "BindToggle f " + gravity;

			// in a bind, and after a ';'.
			const bool bound = listed( "bind f toggle sv_g" ) == "bind f \"toggle sv_gravity\" (World gravity.)|" &&
			                   listed( "bind f \"noclip; toggle sv_g" ) == "bind f \"noclip; toggle " + gravity &&
			                   listed( "bind f \"BindToggle g sv_g" ) == "bind f \"BindToggle g " + gravity;

			// nothing more once the variable is typed: what follows stays as it is.
			return all && typed && key && bound && listed( "toggle sv_cheats 1" ).empty( );
		}

		// Tab goes through every match, not only the ones shown; the
		// list shows a window that follows the choice.
		bool test_completion_cycling( ) {
			const console::Completions      completions = sample_completions( );
			const console::command_entry_t* out[ 8 ]{ };

			// the matches from the first-th on, and how many there are.
			if( !( completions.total( "O" ) == 3 && completions.match( "O", out, 8, 1 ) == 2 &&
			       out[ 0 ]->m_name == "developer" && completions.match( "O", out, 1, 2 ) == 1 &&
			       out[ 0 ]->m_name == "noclip" && completions.match( "O", out, 8, 3 ) == 0 &&
			       completions.total( "noclip 1" ) == 1 && completions.total( "" ) == 6 ) )
				return false;

			// twenty matches: Tab walks all of them and wraps; Shift+Tab goes back.
			std::int32_t selected = -1;

			for( int press = 0; press < 12; ++press )
				selected = console::cycle_index( selected, 20, false );

			if( !( selected == 11 && console::cycle_index( 19, 20, false ) == 0 &&
			       console::cycle_index( -1, 20, true ) == 19 && console::cycle_index( 0, 20, true ) == 19 &&
			       console::cycle_index( 3, 0, false ) == -1 ) )
				return false;

			// eight shown: the window moves only as far as the choice needs.
			if( !( console::shown_first( 0, 7, 8 ) == 0 && console::shown_first( 0, 8, 8 ) == 1 &&
			       console::shown_first( 1, 11, 8 ) == 4 && console::shown_first( 4, 2, 8 ) == 2 &&
			       console::shown_first( 4, 6, 8 ) == 4 && console::shown_first( 5, -1, 8 ) == 5 ) )
				return false;

			return true;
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
			if( !( view.m_rows == 8 && view.m_matching == 50 && view.m_scroll == 0 &&
			       text_is( rows[ 0 ].m_text, "line 49" ) && text_is( rows[ 7 ].m_text, "line 42" ) &&
			       text_is( rows[ 0 ].m_color, "#5B9DFF" ) && text_is( rows[ 1 ].m_color, "#C9CDD3" ) ) )
				return false;

			// the filter, ignoring case.
			view = console::build_view( log, { "PORTAL", 0, 0, false, 5 }, rows, 8 );
			if( !( view.m_rows == 5 && view.m_matching == 5 && text_is( rows[ 4 ].m_text, "portal 0" ) &&
			       text_is( rows[ 0 ].m_text, "portal 40" ) ) )
				return false;

			// scrolled up, new lines don't move the view; past the top, a page still shows.
			view                         = console::build_view( log, { "", 10, 0, false, 5 }, rows, 8 );
			const std::uint64_t anchor   = view.m_newest;
			const bool          scrolled = view.m_scroll == 10 && text_is( rows[ 0 ].m_text, "line 39" );
			log.append( console_kind_t::normal, 0, "new 1\nnew 2\n" );
			view = console::build_view( log, { "", 10, anchor, true, 5 }, rows, 8 );
			if( !( scrolled && view.m_scroll == 12 && text_is( rows[ 0 ].m_text, "line 39" ) ) )
				return false;

			view = console::build_view( log, { "", 1000, 0, false, 5 }, rows, 8 );
			if( !( view.m_scroll == 47 && view.m_rows == 5 && text_is( rows[ 4 ].m_text, "portal 0" ) ) )
				return false;

			// tabs to the next multiple of four.
			log.append( console_kind_t::normal, 0, "a\tb\n" );
			view = console::build_view( log, { "", 0, 0, false, 5 }, rows, 1 );

			return view.m_rows == 1 && text_is( rows[ 0 ].m_text, "a   b" );
		}

		struct fake_game_t {
			ConsoleLog   m_log;
			bool         m_have_log{ true };
			std::string  m_ran;
			std::string  m_applied;          // the console's own settings
			std::int32_t m_also_console{ };  // a second key bound to toggleconsole
			bool         m_in_level{ };
			int          m_pauses{ };
		};

		ConsoleLog* fake_log( void* context ) {
			auto& game = *static_cast< fake_game_t* >( context );
			return game.m_have_log ? &game.m_log : nullptr;
		}

		// the console key and m_also_console open the console; 12 jumps.
		const char* fake_binding( void* context, std::int32_t code ) {
			if( code == sdk::KEY_BACKQUOTE || code == static_cast< fake_game_t* >( context )->m_also_console )
				return "toggleconsole";

			return code == 12 ? "+jump" : nullptr;
		}

		void fake_run( void* context, const char* line ) {
			static_cast< fake_game_t* >( context )->m_ran += std::string{ line } + ";";
		}

		void fake_apply( void* context, const char* line ) {
			static_cast< fake_game_t* >( context )->m_applied += std::string{ line } + ";";
		}

		bool fake_in_level( void* context ) {
			return static_cast< fake_game_t* >( context )->m_in_level;
		}

		bool fake_pause( void* context ) {
			++static_cast< fake_game_t* >( context )->m_pauses;
			return true;
		}

		// the console over the made-up game, on as its row turns it.
		bool install( console::Console& console, const console::console_sources_t& sources ) {
			console.switch_to( true );
			return console.install( sources );
		}

		console::console_sources_t fake_sources( Ui& ui, Events& events, Config& config, fake_game_t& game,
		                                         const std::string& history ) {
			console::console_sources_t sources{ };
			sources.m_ui      = &ui;
			sources.m_events  = &events;
			sources.m_config  = &config;
			sources.m_context = &game;
			sources.m_log     = &fake_log;
			sources.m_binding = &fake_binding;
			sources.m_run     = &fake_run;

			sources.m_history_path = history;
			return sources;
		}

		// developer 1 and no penetration error boxes run once at the start; contimes and con_notifytime
		// follow their settings, only the one that changed, without echoing. contimes gets two more
		// than the lines asked for, since the game shows two fewer.
		bool test_engine_settings( ) {
			Ui                         ui;
			Events                     events;
			Config                     config;
			fake_game_t                game;
			console::Console           console;
			console::console_sources_t sources = fake_sources( ui, events, config, game, "" );
			sources.m_apply                    = &fake_apply;

			game_state_t state{ };
			bool         passed = install( console, sources ) && config.find( "console_developer" ) == invalid_setting;
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			const std::string start = "developer 1;phys_penetration_error_time 0;contimes 0;con_notifytime 8;";
			passed                  = passed && game.m_applied == start && game.m_ran.empty( );

			// nothing again until a setting changes; then only that one.
			events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			passed = passed && game.m_applied == start;
			passed = passed && config.set_integer( config.find( console::Console::notify_lines_setting ), 4 );
			events.dispatch( frame_event_t{ 2, 0.0f, &state } );
			passed = passed && game.m_applied == start + "contimes 6;";

			game.m_applied.clear( );
			passed = passed && config.set_integer( config.find( console::Console::notify_time_setting ), 3 );
			events.dispatch( frame_event_t{ 3, 0.0f, &state } );
			passed = passed && game.m_applied == "con_notifytime 3;";

			console.remove( );
			return passed;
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
			bool             passed = install( console, fake_sources( ui, events, config, game, "" ) ) &&
			              events.listener_count( event_t::frame ) == 1;
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );

			constexpr std::int32_t ui_grave{ Rml::Input::KI_OEM_3 };
			passed = passed && console.on_shortcut( ui_grave, true ) &&
			         console.on_shortcut( ui_grave, false ) &&
			         !console.on_shortcut( ui_key::a, true ) &&
			         !console.on_shortcut( ui_key::f1, true );

			// a key bound to toggleconsole later, once the binds are read again.
			game.m_also_console = 92;  // F1's engine code

			for( std::uint32_t frame = 0; frame < console::Console::binding_interval_frames; ++frame )
				events.dispatch( frame_event_t{ frame, 0.0f, &state } );

			passed = passed && console.on_shortcut( ui_key::f1, true );

			// no UI here: the toggle can't open it, and nothing breaks.
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			passed = passed && !console.showing( );

			game.m_have_log = false;
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );

			// without output to show, the console key isn't taken.
			passed = passed && !console.on_shortcut( ui_grave, true );

			// turned off, with the output back, it isn't taken either.
			console.switch_to( false );
			game.m_have_log = true;
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );
			passed = passed && !console.on_shortcut( ui_grave, true ) && !console.open( );

			console.remove( );
			return passed && events.listener_count( event_t::frame ) == 0;
		}

		// in a level the console key's press goes to the game, whose bind opens the console and pauses
		// at the stock moment; elsewhere the shortcut opens it. a console that couldn't open paused nothing.
		bool test_key_to_game( ) {
			Ui                         ui;
			Events                     events;
			Config                     config;
			fake_game_t                game;
			console::Console           console;
			console::console_sources_t sources = fake_sources( ui, events, config, game, "" );

			// a game that says whether it is in a level, and counts pauses.
			game.m_in_level       = true;
			sources.m_key_to_game = &fake_in_level;
			sources.m_pause       = &fake_pause;

			game_state_t           state{ };
			constexpr std::int32_t ui_grave{ Rml::Input::KI_OEM_3 };
			bool                   passed = install( console, sources );
			events.dispatch( frame_event_t{ 0, 0.0f, &state } );

			// in a level the press is left to the game.
			passed = passed && !console.on_shortcut( ui_grave, true ) &&
			         console.on_shortcut( ui_grave, false );
			events.dispatch( frame_event_t{ 1, 0.0f, &state } );
			passed = passed && !console.showing( ) && game.m_pauses == 0;

			// at the menu: the shortcut takes the key and toggles it (no UI
			// here, so it doesn't open, and nothing pauses).
			game.m_in_level = false;
			events.dispatch( frame_event_t{ 2, 0.0f, &state } );
			passed = passed && console.on_shortcut( ui_grave, true ) &&
			         console.on_shortcut( ui_grave, false );
			events.dispatch( frame_event_t{ 3, 0.0f, &state } );
			passed = passed && !console.showing( ) && !console.holding_pause( ) && game.m_pauses == 0;

			console.remove( );
			return passed;
		}

		// what Enter runs joins the history, which the user data keeps.
		bool test_history_file( ) {
			// run two commands and a blank one.
			TempFolder        folder{ "console" };
			const std::string path = folder.file( "console_history.txt" );
			Ui                ui;
			Events            events;
			Config            config;
			fake_game_t       game;
			{
				console::Console console;
				bool             passed = install( console, fake_sources( ui, events, config, game, path ) );
				console.set_input( "sv_cheats 1" );
				console.submit( );
				console.text( "noclip" );
				console.key( ui_key::enter, false, false );
				console.key( ui_key::enter, false, false );  // blank: not kept
				passed = passed && console.history_size( ) == 2;
				console.remove( );

				if( !passed )
					return false;
			}

			// the next session reads them back.
			std::string      saved;
			console::Console console;
			const bool       passed = read_file( path, saved ) && saved == "sv_cheats 1\nnoclip\n" &&
			                    install( console, fake_sources( ui, events, config, game, path ) ) &&
			                    console.history_size( ) == 2;
			console.remove( );

			return passed;
		}

		// the filter box's text is the Console > Filter setting. the box
		// starts with the saved text; what is typed into it is stored and
		// saved as the console goes away; the Settings row changes the box.
		bool test_filter_setting( ) {
			TempFolder  folder{ "console_filter" };
			Ui          ui;
			Events      events;
			fake_game_t game;
			{
				Config           config;
				console::Console console;
				bool             passed = config.load( folder.path( ) ) &&
				              install( console, fake_sources( ui, events, config, game, "" ) );
				const setting_id_t    filter = config.find( console::Console::filter_setting );
				const setting_info_t* info   = config.info( filter );
				passed                       = passed && info && std::string{ info->m_section } == "Console" &&
				         info->m_type == setting_type_t::text && console.filter( ).empty( );

				// the Settings row: the box follows at once.
				passed = passed && config.set_text( filter, "portal" ) && console.filter( ) == "portal";

				// typed into the box (Ctrl+F, then text): stored as the console goes away.
				console.key( ui_key::f, true, false );
				console.text( " gun" );
				passed = passed && console.filter( ) == "portal gun" && std::string{ config.text( filter ) } == "portal";
				console.remove( );

				passed = passed && std::string{ config.text( filter ) } == "portal gun" && config.save( );
				if( !passed )
					return false;
			}

			// the next session: the saved text is in the box; empty is no filter.
			Config           config;
			console::Console console;
			bool             passed = config.load( folder.path( ) ) &&
			              install( console, fake_sources( ui, events, config, game, "" ) ) &&
			              console.filter( ) == "portal gun";
			console.set_filter( "" );
			console.remove( );
			passed = passed && config.text( config.find( console::Console::filter_setting ) )[ 0 ] == 0;

			return passed;
		}

		// the input line's keys: Shift+arrows and Ctrl+A select, Ctrl+X cuts,
		// typing replaces; a press in the output sends Ctrl+A there instead.
		bool test_selection_keys( ) {
			Ui               ui;
			Events           events;
			Config           config;
			fake_game_t      game;
			console::Console console;
			bool             passed = install( console, fake_sources( ui, events, config, game, "" ) ) &&
			              config.find( console::Console::height_setting ) != invalid_setting;
			std::size_t start{ };
			std::size_t end{ };

			// select the last two characters and cut them.
			console.set_input( "sv_gravity 300" );
			console.key( ui_key::left, false, true );
			console.key( ui_key::left, false, true );
			passed = passed && console.input_selection( start, end ) && start == 12 && end == 14;
			console.key( ui_key::x, true, false );
			passed = passed && console.input( ) == "sv_gravity 3" && !console.input_selection( start, end );

			// select all and type over it.
			console.key( ui_key::a, true, false );
			passed = passed && console.input_selection( start, end ) && start == 0 && end == 12;
			console.text( "noclip" );
			passed = passed && console.input( ) == "noclip" && !console.input_selection( start, end );

			// a key without shift drops the selection.
			console.select_input( 2, 4 );
			passed = passed && console.input_selection( start, end ) && start == 2 && end == 4;
			console.key( ui_key::home, false, false );
			passed = passed && !console.input_selection( start, end );

			// with no rows shown (the console isn't open here) a press in the
			// output selects nothing, but Ctrl+A goes to the output, not the line.
			console.select_output( 0, 0, 0, 3 );
			console.key( ui_key::a, true, false );
			passed = passed && !console.input_selection( start, end );

			console.remove( );
			return passed;
		}

		bool near_value( float value, float expected ) {
			return value > expected - 0.01f && value < expected + 0.01f;
		}

		// the percent and pixel sizes stay within their limits.
		bool height_sizes_have_limits( ) {
			return near_value( console::console_height_percent( 540.0f, 1080.0f, 1.0f ), 50.0f ) &&
			       near_value( console::console_height_percent( 10.0f, 1080.0f, 1.0f ), 22000.0f / 1080.0f ) &&
			       near_value( console::console_height_percent( 5000.0f, 1080.0f, 1.0f ),
			                   ( 1080.0f - 48.0f ) * 100.0f / 1080.0f ) &&
			       near_value( console::console_height_percent( 10.0f, 1080.0f, 1.5f ), 33000.0f / 1080.0f ) &&
			       near_value( console::console_height_pixels( 99.0f, 2160.0f, 2.0f ), 2160.0f - 96.0f ) &&
			       near_value( console::console_height_pixels( 40.0f, 1080.0f, 1.0f ), 432.0f );
		}

		// one session's console and config, and the frames it is given.
		struct height_session_t {
			Config           m_config;
			console::Console m_console;
			Events&          m_events;
			std::uint64_t    m_frame{ };
			game_state_t     m_state{ };

			void next( ) {
				m_events.dispatch( frame_event_t{ m_frame++, 0.0f, &m_state } );
			}
		};

		bool height_follows_drag( height_session_t& session, setting_id_t height ) {
			console::Console& console = session.m_console;
			Config&           config  = session.m_config;

			// it starts at the default.
			session.next( );

			if( !( near_value( console.height( ), 40.0f ) && config.integer( height ) == 40 ) )
				return false;

			// held 6 px below the edge (at 432 px of 1080): the edge keeps that offset and follows at once.
			console.resize_press( 438.0f, 1080.0f, 1.0f );
			console.resize_move( 654.0f );
			session.next( );

			if( !( near_value( console.height( ), 60.0f ) && config.integer( height ) == 40 ) )
				return false;

			// the height is saved on release.
			console.resize_move( 650.0f );
			console.resize_release( );
			session.next( );

			return near_value( console.height( ), 64400.0f / 1080.0f ) && config.integer( height ) == 60;
		}

		bool height_stops_at_limits( height_session_t& session, setting_id_t height ) {
			console::Console& console = session.m_console;
			Config&           config  = session.m_config;

			// past the bottom: the screen less the margin.
			console.resize_press( 650.0f, 1080.0f, 1.0f );
			console.resize_move( 4000.0f );
			console.resize_release( );
			session.next( );

			if( !( near_value( console.height( ), 103200.0f / 1080.0f ) && config.integer( height ) == 96 ) )
				return false;

			// past the top: the least height, here at 1.5 dp per pixel.
			console.resize_press( 1032.0f, 1080.0f, 1.5f );
			console.resize_move( 0.0f );
			console.resize_release( );
			session.next( );

			return near_value( console.height( ), 33000.0f / 1080.0f ) && config.integer( height ) == 31;
		}

		bool height_resets_and_follows_the_setting( height_session_t& session, setting_id_t height ) {
			console::Console& console = session.m_console;
			Config&           config  = session.m_config;

			// a double click: the default, and the drag it started ends.
			console.resize_press( 330.0f, 1080.0f, 1.0f );
			console.resize_reset( );
			console.resize_move( 900.0f );
			console.resize_release( );
			session.next( );

			if( !( near_value( console.height( ), 40.0f ) && config.integer( height ) == 40 ) )
				return false;

			// the Settings row: shown as it changes.
			if( !config.set_integer( height, 72 ) )
				return false;

			session.next( );

			if( !near_value( console.height( ), 72.0f ) )
				return false;

			// a last drag, to half the screen.
			console.resize_press( 777.6f, 1080.0f, 1.0f );
			console.resize_move( 540.0f );
			console.resize_release( );
			session.next( );

			return near_value( console.height( ), 50.0f ) && config.integer( height ) == 50;
		}

		// the bottom edge's drag sizes the console within limits in dp (header, input, footer and about
		// 3 lines; the screen less a margin), saved as the setting and read back the next session.
		// a double click puts the default back.
		bool test_height_drag( ) {
			if( !height_sizes_have_limits( ) )
				return false;

			TempFolder  folder{ "console_height" };
			Ui          ui;
			Events      events;
			fake_game_t game;

			// the first session drags the edge about.
			{
				height_session_t  session{ { }, { }, events };
				Config&           config  = session.m_config;
				console::Console& console = session.m_console;

				if( !( config.load( folder.path( ) ) &&
				       install( console, fake_sources( ui, events, config, game, "" ) ) ) )
					return false;

				const setting_id_t height = config.find( console::Console::height_setting );

				if( !( height_follows_drag( session, height ) && height_stops_at_limits( session, height ) &&
				       height_resets_and_follows_the_setting( session, height ) ) )
					return false;

				console.remove( );

				// the Client saves; the console only set the value.
				if( !config.save( ) )
					return false;
			}

			// the next session starts at the saved height.
			height_session_t session{ { }, { }, events };

			if( !( session.m_config.load( folder.path( ) ) &&
			       install( session.m_console, fake_sources( ui, events, session.m_config, game, "" ) ) ) )
				return false;

			session.next( );
			const bool restored = near_value( session.m_console.height( ), 50.0f );
			session.m_console.remove( );

			return restored;
		}

		// the takeover hooks only once the client module is there; never in a test.
		bool test_takeover( ) {
			Events          events;
			ConsoleTakeover takeover;
			takeover.use( { &events } );
			takeover.install( );

			const bool   installed = events.listener_count( event_t::frame ) == 1;
			game_state_t state{ };

			// with no client module it keeps waiting, and remove stops it.
			for( std::uint32_t frame = 0; frame <= frontend::find_interval_frames; ++frame )
				events.dispatch( frame_event_t{ frame, 0.0f, &state } );

			const bool waiting = !takeover.hooked( ) && events.listener_count( event_t::frame ) == 1;

			takeover.remove( );
			return installed && waiting;
		}

		// what the console was given, instead of tier0's Msg.
		std::string g_printed;

		void keep_printed( const char* format, ... ) {
			char    text[ 256 ];
			va_list arguments;
			va_start( arguments, format );
			std::vsnprintf( text, sizeof( text ), format, arguments );
			va_end( arguments );
			g_printed += text;
		}

		// prints on a thread of its own, and keeps what the console had got by then.
		void print_from_thread( std::string& seen ) {
			console_print( "from a thread\n" );
			console_flush( );
			seen = g_printed;
		}

		// another thread's line waits for the main thread's next frame.
		bool test_other_thread_prints( ) {
			console_connect( &keep_printed );

			// what earlier tests' threads printed goes first.
			console_flush( );
			g_printed.clear( );

			std::string seen_by_thread;
			std::thread printer{ print_from_thread, std::ref( seen_by_thread ) };
			printer.join( );

			const bool waits = seen_by_thread.empty( ) && g_printed.empty( );

			// once, and in one piece.
			console_flush( );
			const bool printed = g_printed == "from a thread\n";
			console_flush( );
			const bool once = g_printed == "from a thread\n";

			console_connect( nullptr );
			return waits && printed && once;
		}

		// log visitor: keeps the newest line's kind and colour, and stops.
		bool keep_look( void* context, const console_line_t& line ) {
			console_line_t& newest = *static_cast< console_line_t* >( context );
			newest.m_kind          = line.m_kind;
			newest.m_color         = line.m_color;

			return false;
		}

		// the engine gets a display object with its four methods in the slots it calls, and each print through them is
		// a line of its kind in the log.
		bool test_capture( ) {
			fake_object_t cvar;
			cvar.m_table[ 22 ] = reinterpret_cast< void* >( &note1< 22 > );
			cvar.m_table[ 23 ] = reinterpret_cast< void* >( &note1< 23 > );

			// install it.
			ConsoleCapture capture;
			if( !capture.install( reinterpret_cast< sdk::ICvar* >( &cvar ) ) || !capture.log( ) )
				return false;

			void* const display = cvar.m_argument;
			if( !display || !cvar.called( 22, display ) )
				return false;

			// ColorPrint, as the engine calls it.
			console_line_t     newest{ };
			const std::uint8_t orange[]{ 0xff, 0x80, 0x10, 0xff };
			call_virtual< void >( display, 0, &orange[ 0 ], "orange\n" );
			capture.log( )->visit( &keep_look, &newest );
			const bool colored = newest.m_kind == console_kind_t::colored && newest.m_color == 0xff8010;

			// Print.
			call_virtual< void >( display, 1, "plain\n" );
			capture.log( )->visit( &keep_look, &newest );
			const bool plain = newest.m_kind == console_kind_t::normal;

			// DPrint.
			call_virtual< void >( display, 2, "detail\n" );
			capture.log( )->visit( &keep_look, &newest );
			const bool detail = newest.m_kind == console_kind_t::developer;

			// GetConsoleText gives an empty text.
			char text[ 8 ]{ "before" };
			call_virtual< void >( display, 3, &text[ 0 ], sizeof( text ) );

			// take it out. the log stays.
			capture.remove( );
			const bool removed = cvar.called( 23, display ) && !capture.installed( );

			return colored && plain && detail && !text[ 0 ] && removed &&
			       newest_lines( *capture.log( ) ) == "detail|plain|orange|";
		}

		const test_t tests[]{
		    { "console text from another thread", &test_other_thread_prints },
		    { "console log lines", &test_log_lines },
		    { "console log long lines", &test_log_long_lines },
		    { "console log repeats", &test_log_repeats },
		    { "console folded messages", &test_folded_messages },
		    { "console indented messages", &test_indented_messages },
		    { "console capture", &test_capture },
		    { "console line editor", &test_line_editor },
		    { "console line editor selection", &test_line_editor_selection },
		    { "console output selection", &test_output_selection },
		    { "console selection text", &test_selection_text },
		    { "console marked rows", &test_mark_rows },
		    { "console field view", &test_view_field },
		    { "console keys select and cut", &test_selection_keys },
		    { "console paste line", &test_paste_line },
		    { "console history", &test_history },
		    { "console completions", &test_completions },
		    { "console completed lines", &test_completed_lines },
		    { "console listed values", &test_listed_values },
		    { "console listed variables", &test_listed_variables },
		    { "console completion cycling", &test_completion_cycling },
		    { "console engine settings", &test_engine_settings },
		    { "console filter setting", &test_filter_setting },
		    { "console height drag", &test_height_drag },
		    { "console view", &test_view },
		    { "console shortcut", &test_shortcut },
		    { "console key to game", &test_key_to_game },
		    { "console history file", &test_history_file },
		    { "console takeover waits for the client", &test_takeover },
		};
	}

	const add_tests_t add{ tests };
}
