#pragma once

#include <map>
#include <memory>
#include <string>

// files the UI reads from memory instead of the disk: a content mod's, as they were when it loaded and was hashed. what
// changes in its folder later never reaches the screen, whenever the UI first asks for a picture.
namespace p2sr {
	// a folder's files: each one's bytes by its path in there, with '/'.
	using held_files_t = std::map< std::string, std::string >;

	// from now on the UI reads this folder's files only from here, until it is released. any thread.
	void hold_ui_files( const std::string& folder, held_files_t files );
	void release_ui_files( const std::string& folder );

	// true for a path in a held folder: its bytes, or null for a file that isn't one of the held ones. shared, as the UI
	// may still read them when the folder is released. asked when the UI opens a file, never per frame. any thread.
	bool held_ui_file( const std::string& path, std::shared_ptr< const std::string >& bytes );
}
