#pragma once

#include <string>

// the boot step's dialogs, before the game starts: a question with two labelled buttons, never
// Yes and No, and the reason why the game can't start. on Linux they are zenity's or kdialog's.
namespace p2sr::os {
	enum class choice_t {
		first,
		second,       // the default: Enter, Escape and closing the dialog pick it
		unavailable,  // no dialog could be shown; the reason is in problem
	};

	// heading over text, then the two choices. a choice's first line is its
	// button, a second line after '\n' the note under it. UTF-8.
	choice_t ask_two( const char* title, const char* heading, const char* text, const char* first, const char* second,
	                  std::string& problem );

	// one message with one button, for a start that fails; returns once it is closed. UTF-8.
	void show_error( const char* title, const std::string& text );
}
