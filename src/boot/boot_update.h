#pragma once

#include <string>

// a staged update, shared by the core, which stages it, and the boot
// binary, which applies it at the next start before it loads the core. All
// of it lives in <client>/update/, inside the client's own folder:
//   staged/      the unpacked, checked package of the new version
//   staged.txt   that version, written last: a staged/ without it is partial;
//                a second line "chosen" when the player picked it on a
//                development build
//   applying.txt the swap's journal while it runs, so a start after a crash
//                puts the old files back
//   backup/      the old files the swap moved aside, until the next start
//   result.txt   the last swap's outcome, for the core to tell the player
// Nothing here touches the Portal 2 folder.
namespace p2sr::boot {
	// <client>/update.
	std::string update_folder( const std::string& client_folder );

	// the folder the core unpacks into, and the one it renames to staged/.
	std::string staging_folder( const std::string& client_folder );
	std::string staged_folder( const std::string& client_folder );

	// marks staged/ complete for version; chosen says the player picked it
	// from Settings on a development build. false when it can't be written.
	bool mark_staged( const std::string& client_folder, const std::string& version, bool chosen = false );

	// the version staged/ holds; false when nothing complete is staged.
	bool staged_version( const std::string& client_folder, std::string& version );

	// whether the staged update is one the player chose (mark_staged).
	bool staged_chosen( const std::string& client_folder );

	// drops a staged update: staged/, its mark and a half-made staging/.
	void discard_staged( const std::string& client_folder );

	enum class apply_t {
		nothing,  // no staged update newer than this build, or a development build's own
		applied,  // the new version's files are in place: start its boot binary
		failed,   // the swap failed and the old files are back; problem says why
	};

	// the swap: every top-level item of staged/ replaces the client folder's
	// item of that name (a whole folder at once), except mods/ and
	// triggers/, where each item inside replaces its namesake, so a player's
	// own files there stay. The old items move to backup/ first; any failure
	// moves everything back. boot and core are the names the package must
	// hold (p2sr.exe and p2sr_core.dll on Windows). A staged version that
	// isn't newer than own_version is dropped. A development build installs
	// only a version the player chose (mark_staged), whatever its number;
	// anything else waits. Also finishes what an interrupted swap left and
	// clears the last swap's backup.
	apply_t apply_update( const std::string& client_folder, const char* own_version, const char* boot, const char* core,
	                      std::string& version, std::string& problem );

	// the last swap's outcome, written by apply_update.
	struct update_result_t {
		std::string m_version;
		bool        m_applied{ };
		std::string m_problem;  // why it failed; empty when applied
	};

	// reads and removes result.txt; false when there is none.
	bool take_update_result( const std::string& client_folder, update_result_t& result );
}
