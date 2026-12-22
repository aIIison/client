#pragma once

#include <string>

// a question before the game starts, for the boot step: one dialog
// with two labelled buttons, never Yes and No. not part of os.h;
// dialog_windows.cpp (a Task dialog) and dialog_linux.cpp (none yet).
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
}
