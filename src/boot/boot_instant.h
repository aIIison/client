#pragma once

#include "boot_film.h"

// instant savestates for one start: after a game that had them the boot step asks
// before the game starts, and tells the core the answer through
// game_restart::instant_variable.
namespace p2sr::boot {
	// the question is a part of the startup film where that can play, else a dialog. test_mode: a -p2sr_test start, whose
	// P2SR_INSTANT_ANSWER answers in place of the player. logs what it decided and why. true when the film plays now.
	bool choose_instant_savestates( const folders_t& folders, bool test_mode );
}
