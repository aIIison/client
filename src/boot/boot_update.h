#pragma once

#include <string>

// a staged update in <client>/update/ (docs/releasing.md, "Installing"): the core stages it,
// and the boot step applies it before it loads the core.
namespace p2sr::boot {
	// <client>/update.
	std::string update_folder( const std::string& client_folder );

	// the folder the core unpacks an update into.
	std::string staged_folder( const std::string& client_folder );

	// marks staged/ complete for version; chosen says the player picked it
	// from Settings on a development build. false when it can't be written.
	bool mark_staged( const std::string& client_folder, const std::string& version, bool chosen = false );

	// the version staged/ holds; false when nothing complete is staged.
	bool staged_version( const std::string& client_folder, std::string& version );

	// whether the staged update is one the player chose (mark_staged).
	bool staged_chosen( const std::string& client_folder );

	// whether the staged update leaves the startup film's files as they are: a film that plays holds them open.
	bool keeps_film( const std::string& client_folder );

	// drops a staged update, whole or not: staged/ and its mark.
	void discard_staged( const std::string& client_folder );

	enum class apply_t {
		nothing,  // no staged update newer than this build, or a development build's own
		applied,  // the new version's files are in place: start its boot binary
		failed,   // the swap failed and the old files are back; problem says why
	};

	// the swap; any failure moves everything back. boot and core are the names the package must
	// hold. a version that isn't newer than own_version is dropped, and a development build
	// installs only one the player chose.
	apply_t apply_update( const std::string& client_folder, const char* own_version, const char* boot, const char* core,
	                      std::string& version, std::string& problem );

	// the last swap's outcome, written by apply_update.
	struct update_result_t {
		std::string m_version;
		bool        m_applied{ };
		std::string m_problem;  // why it failed; empty when applied
	};

	// reads the outcome from result.txt and removes the file; false when there is none. a failure that couldn't be
	// written there is in the environment instead, where a second call finds it again.
	bool take_update_result( const std::string& client_folder, update_result_t& result );
}
