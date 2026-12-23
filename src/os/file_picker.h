#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// the system's file picker, for importing a file the player has (a LiveSplit
// splits file, #1244; SAR configs, #1243). not part of os.h, like shell.h.
// file_picker_windows.cpp: the common item dialog; file_picker_linux.cpp:
// zenity, else kdialog.
namespace p2sr::os {
	enum class pick_status_t : std::uint8_t {
		waiting,      // the picker is still open
		picked,       // m_path holds the chosen file
		cancelled,    // the player closed the picker without a file
		unavailable,  // no picker could be shown; the reason is in m_problem
	};

	// one open picker. its owner polls m_status (a single load, cheap enough
	// for every frame) and reads m_path or m_problem once it isn't waiting.
	struct file_pick_t {
		std::atomic< pick_status_t > m_status{ pick_status_t::waiting };
		std::string                  m_path;     // UTF-8, '/' separators
		std::string                  m_problem;  // why it was unavailable
		std::vector< std::string >   m_paths;    // every chosen file, m_path first (pick_files; pick_file's one)
	};

	// opens the picker for one existing file and returns at once: the dialog
	// runs on a thread of its own, so the game keeps running behind it.
	// filter_label names the kind of file ("LiveSplit splits"); extension
	// (without the dot, e.g. "lss") is the only one listed. strings are
	// copied. never null: when no thread could be started the pick is
	// already unavailable.
	std::shared_ptr< const file_pick_t > pick_file( const char* title, const char* filter_label,
	                                                const char* extension );

	// the same picker for one or more files at once: m_paths has each.
	std::shared_ptr< const file_pick_t > pick_files( const char* title, const char* filter_label,
	                                                 const char* extension );
}
