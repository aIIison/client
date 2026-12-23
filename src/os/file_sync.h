#pragma once

#include <cstdio>
#include <string>

// the client's own files where the C++ library doesn't say enough: written data that has to reach the disk, and
// reading a file that may be renamed or deleted meanwhile.
namespace p2sr::os {
	// flushes the file at path (UTF-8, '/' separators) through the OS cache:
	// FlushFileBuffers on Windows, fsync on Linux. for a folder, Linux
	// flushes its entries, so a rename inside it survives a power cut;
	// Windows has nothing to flush and reports true. false when the path
	// can't be opened or the flush fails. never call it per frame.
	bool sync_file( const std::string& path );

	// opens the file at path (UTF-8) for reading its bytes; the caller closes it. Windows refuses to rename or
	// delete a file that a stream or fopen has open, but not one opened here; Linux never refuses. null when it
	// can't be opened.
	std::FILE* open_shared( const std::string& path );
}
