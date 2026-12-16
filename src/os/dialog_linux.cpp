#include "dialog.h"

// no dialog on Linux yet: the restart that leads to the question isn't
// ported (#1200), so a start there asks nothing and goes without.
namespace p2sr::os {
	choice_t ask_two( const char*, const char*, const char*, const char*, const char*, std::string& problem ) {
		problem = "the boot step has no dialog on Linux yet";
		return choice_t::unavailable;
	}
}
