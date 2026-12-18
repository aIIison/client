#pragma once

#include <string>

// durability for the client's own files, behind the os layer: the data of a
// file that was written and closed reaches the disk before this returns.
namespace p2sr::os {
	// flushes the file at path (UTF-8, '/' separators) through the OS cache:
	// FlushFileBuffers on Windows, fsync on Linux. for a folder, Linux
	// flushes its entries, so a rename inside it survives a power cut;
	// Windows has nothing to flush and reports true. false when the path
	// can't be opened or the flush fails. never call it per frame.
	bool sync_file( const std::string& path );
}
