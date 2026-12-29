#include "dialog.h"

#include "desktop_linux.h"

#include <cstring>
#include <string>

namespace p2sr::os {
	namespace {
		// a choice's first line is its button, the rest the note about it.
		struct choice_text_t {
			std::string m_button;
			std::string m_note;
		};

		choice_text_t split( const char* choice ) {
			const char* const end = std::strchr( choice, '\n' );
			if( !end )
				return { choice, "" };

			return { std::string{ choice, end }, end + 1 };
		}

		// zenity reads its text as Pango markup.
		std::string escaped( const std::string& text ) {
			std::string out;

			for( const char letter : text ) {
				if( letter == '&' )
					out += "&amp;";
				else if( letter == '<' )
					out += "&lt;";
				else if( letter == '>' )
					out += "&gt;";
				else
					out += letter;
			}

			return out;
		}

		// these buttons have no room for a note, so the text has both.
		std::string note_line( const choice_text_t& choice ) {
			return choice.m_note.empty( ) ? "" : "\n\n" + choice.m_button + ": " + choice.m_note;
		}
	}

	choice_t ask_two( const char* title, const char* heading, const char* text, const char* first, const char* second,
	                  std::string& problem ) {
		const choice_text_t one   = split( first );
		const choice_text_t other = split( second );
		const std::string   body  = std::string{ text } + note_line( one ) + note_line( other );

		// zenity first, as for the file picker: 0 is its OK button, 1 the other one, Escape
		// and closing it.
		const program_result_t zenity = run_desktop_program(
		    { "zenity", "--question", std::string{ "--title=" } + title,
		      "--text=<big><b>" + escaped( heading ) + "</b></big>\n\n" + escaped( body ), "--ok-label=" + one.m_button,
		      "--cancel-label=" + other.m_button, "--default-cancel", "--width=480" } );
		if( zenity.m_ran && zenity.m_code <= 1 )
			return zenity.m_code == 0 ? choice_t::first : choice_t::second;

		// then kdialog, which has no way to pick the button Enter presses.
		const program_result_t kdialog =
		    run_desktop_program( { "kdialog", "--title", title, "--yesno", std::string{ heading } + "\n\n" + body,
		                           "--yes-label", one.m_button, "--no-label", other.m_button } );
		if( kdialog.m_ran && kdialog.m_code <= 2 )
			return kdialog.m_code == 0 ? choice_t::first : choice_t::second;

		problem = "no dialog could be shown: install zenity or kdialog";
		return choice_t::unavailable;
	}

	void show_error( const char* title, const std::string& text ) {
		const program_result_t zenity = run_desktop_program(
		    { "zenity", "--error", std::string{ "--title=" } + title, "--text=" + escaped( text ), "--width=480" } );
		if( zenity.m_ran )
			return;

		run_desktop_program( { "kdialog", "--title", title, "--error", text } );
	}
}
