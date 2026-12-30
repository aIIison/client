#pragma once

#include "update_check/release_check.h"

#include <string>

// the startup film over this start, and the updates: one that waits goes in before anything else, and one that came out
// since the last start goes in while the film plays. either way the new p2sr then has to run in place of this one.
namespace p2sr::boot {
	// what this start runs from.
	struct folders_t {
		std::string m_client;  // the one p2sr is in
		std::string m_data;    // the user data folder of this run; empty when there is none
		std::string m_game;
	};

	// covers the start with the film. asks: it has the question about instant savestates in it (os/splash.h). false where
	// it can't play, and when one plays already.
	bool start_film( const folders_t& folders, bool test_mode, bool asks = false );

	// swaps a staged update in. true when it did, with its version.
	bool install_staged( const std::string& client_folder, const update_check::package_kind_t& package,
	                     std::string& version );

	// asks for the newest release and swaps a newer one in, with a line on the film that says so. true when it did, with
	// its version. whatever takes too long is left to the core's own check, which runs while the player plays.
	bool install_behind_film( const folders_t& folders, const update_check::package_kind_t& package, bool test_mode,
	                          std::string& version );
}
