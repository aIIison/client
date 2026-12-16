#pragma once

#include <string>

// instant savestates for one start (#1218): after a game that had them the
// boot step asks before the game starts, through os/dialog.h, and tells
// the core the answer through game_restart::instant_variable. both OSes.
namespace p2sr::boot {
	// folder is the run's user data folder; test_mode a -p2sr_test start,
	// whose P2SR_INSTANT_ANSWER answers in place of the dialog. logs what it
	// decided and why.
	void choose_instant_savestates( const std::string& folder, bool test_mode );
}
