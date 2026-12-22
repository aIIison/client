#pragma once

#include "sar_plan.h"
#include "sar_script.h"

#include <string>
#include <vector>

// which of the player's cfg files the SAR setup import reads: the
// game's autoexec.cfg and every file it execs, srconfigs (by its folder),
// and the other .cfg files at the top of the cfg folder that use SAR's
// words, which players exec by hand (an exec.cfg); plus a file the player
// picks. Files are only ever read: the game folder is never written.
// Portable; runs when the import screen opens, never per frame.
namespace p2sr::sar_import {
	struct cfg_file_t {
		std::string m_name;  // as exec names it: "autoexec.cfg", "srconfigs/srconfigs.cfg"
		std::string m_path;  // where it is read from
		std::string m_note;  // what it is, for the list: "Runs at every start"
		bool        m_chosen{ true };
		bool        m_picked{ };  // the player picked it (outside the cfg folder, maybe)
		std::string m_parent;     // the listed file that runs it ("autoexec.cfg"); empty for one read on its own
		std::string m_runner;     // the file whose exec runs it, for the review's tree; empty for one read on its own
	};

	// the game's own files that hold no SAR setup.
	bool game_file( const std::string& name ) noexcept;

	// the files in a cfg folder worth importing; autoexec.cfg first. Each
	// is followed by the files it runs (m_parent), which go with its switch.
	// Only autoexec.cfg (and what it runs) starts chosen: the game runs it
	// anyway, while the others are the player's to pick.
	std::vector< cfg_file_t > find_cfg_files( const std::string& cfg_folder );

	// a file the player picked, and the files it runs; its execs still read
	// from the cfg folder, as the game's would. Files listed already aren't
	// repeated.
	std::vector< cfg_file_t > picked_files( const std::string& cfg_folder, const std::string& path,
	                                        const std::vector< cfg_file_t >& listed );

	// runs the chosen files in order, as the game would have at its start.
	script_t read_setup( const std::string& cfg_folder, const std::vector< cfg_file_t >& files );

	// read_setup, then the plan for what it found, with a note for each
	// file that binds imported keys again.
	plan_t plan_setup( const std::string& cfg_folder, const std::vector< cfg_file_t >& files,
	                   const plan_sources_t& sources );
}
