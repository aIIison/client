#pragma once

#include "sar_plan.h"
#include "sar_script.h"

#include <string>
#include <vector>

// which of the player's cfg files the SAR setup import reads (#1243): the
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
	};

	// the game's own files that hold no SAR setup.
	bool game_file( const std::string& name ) noexcept;

	// the files in a cfg folder worth importing; autoexec.cfg first.
	std::vector< cfg_file_t > find_cfg_files( const std::string& cfg_folder );

	// a file the player picked; its execs still read from the cfg folder,
	// as the game's would.
	cfg_file_t picked_file( const std::string& path );

	// runs the chosen files in order, as the game would have at its start.
	script_t read_setup( const std::string& cfg_folder, const std::vector< cfg_file_t >& files );

	// read_setup, then the plan for what it found.
	plan_t plan_setup( const std::string& cfg_folder, const std::vector< cfg_file_t >& files, const plan_sources_t& sources );
}
